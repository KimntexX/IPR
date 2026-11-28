"""Learn pixel selection from a frozen set of SAM proposals and IPR gestures."""
import argparse
from collections import defaultdict
from datetime import datetime, timezone
from hashlib import sha256 as raster_sha256
from pathlib import Path
import random
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from torch import nn
from torch.nn import functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, prompts, quality
from study_guided_sam_multi_proposal import prompt_variants


class PixelFusion(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers = nn.Sequential(
            nn.Conv2d(14, 16, 3, padding=1), nn.SiLU(),
            nn.Conv2d(16, 24, 3, dilation=2, padding=2), nn.SiLU(),
            nn.Conv2d(24, 24, 3, dilation=4, padding=4), nn.SiLU(),
            nn.Conv2d(24, 16, 3, dilation=8, padding=8), nn.SiLU(),
            nn.Conv2d(16, 1, 1))
        nn.init.zeros_(self.layers[-1].weight)
        nn.init.zeros_(self.layers[-1].bias)

    def forward(self, inputs):
        prior = (inputs[:, 4:] > .5).float().mean(1, keepdim=True).clamp(.02, .98)
        return torch.logit(prior) + self.layers(inputs)


def prepare(predictor, rgb, guide, guard, side):
    image, coarse, box = prompts(rgb, guide)
    predictor.set_image(image)
    try:
        proposals = []
        for _, mask, points, labels, multi in prompt_variants(coarse, box):
            guard()
            logits, _, _ = predictor.predict(mask_input=mask, point_coords=points,
                                              point_labels=labels, multimask_output=multi, return_logits=True)
            if not np.isfinite(logits).all():
                raise RuntimeError("Nonfinite proposal")
            proposals.extend(logits)
    finally:
        predictor.reset_predictor()
    if len(proposals) != 10:
        raise RuntimeError(f"Expected ten proposals, got {len(proposals)}")
    left, top, right, bottom = box
    size = (max(1, round((right-left)*side/1024)), max(1, round((bottom-top)*side/1024)))
    color = np.asarray(Image.fromarray(image).crop(box).resize(size, Image.Resampling.BOX)).transpose(2, 0, 1)
    gesture = np.asarray(Image.fromarray(guide.astype(np.uint8)*255).resize(size, Image.Resampling.BOX))[None]
    scores = [np.asarray(Image.fromarray(logit).crop(box).resize(size, Image.Resampling.BILINEAR))
              for logit in proposals]
    soft = np.rint((np.clip(np.stack(scores), -8., 8.) + 8.) * (255./16.)).astype(np.uint8)
    first = np.asarray(Image.fromarray(proposals[0]).crop(box).resize(guide.shape[::-1], Image.Resampling.BILINEAR)) > 0
    return np.concatenate((color, gesture, soft)), first


def prepare_train(rows, predictor, guard, side):
    samples = defaultdict(list)
    proof = []
    previous = None
    for row in sorted(rows, key=lambda r: r["object_id"]):
        guard()
        if row["object_id"] != previous:
            rgb, truth = read_object([row])
            previous = row["object_id"]
        guide = raster(row)
        features, _ = prepare(predictor, rgb, guide, guard, side)
        labels = np.asarray(Image.fromarray(truth).resize(features.shape[:0:-1], Image.Resampling.NEAREST))
        if min(np.count_nonzero(labels==255), np.count_nonzero(labels==0)) < 16:
            continue
        positives, negatives = features[4:] >= 128, features[4:] < 128
        dispute = positives.any(0) & negatives.any(0)
        centers = np.argwhere(dispute)[::max(1, int(dispute.sum())//1024)]
        samples[row["capture_id"]].append((features, labels, centers))
        proof.append({k:row[k] for k in ("image", "capture_id", "object_id", "guide", "truth_sha256",
                                        "source_sha256", "leakage_group")}
                     | {"gesture_raster_sha256": raster_sha256(guide.tobytes()).hexdigest(), "origin": row["origin"]})
        if len(proof)%16 == 0:
            print(f"Prepared {len(proof)} gestures", flush=True)
    return samples, proof


def draw(samples, rng, side):
    features, truth, centers = rng.choice(samples[rng.choice(sorted(samples))])
    height, width = truth.shape
    if len(centers) and rng.random() < .8:
        y, x = rng.choice(centers)
        y += rng.randrange(-side//4, side//4)
        x += rng.randrange(-side//4, side//4)
    else:
        y, x = rng.randrange(height), rng.randrange(width)
    y = max(0, min(y - side//2, height-side))
    x = max(0, min(x - side//2, width-side))
    area = np.s_[y:y+side, x:x+side]
    a, b = features[:, area[0], area[1]], truth[area]
    padding = ((0, side-b.shape[0]), (0, side-b.shape[1]))
    return np.pad(a, ((0, 0), *padding), mode="edge"), np.pad(b, padding, constant_values=128)


def loss(logits, inputs, labels):
    foreground = (labels == 255).float()
    active = inputs[:, 4:] > .5
    uncertain = active.any(1, keepdim=True) & (~active).any(1, keepdim=True)
    edge = F.max_pool2d(foreground, 5, stride=1, padding=2) + F.max_pool2d(-foreground, 5, stride=1, padding=2)
    weight = (labels != 128) * (1 + 3*uncertain + 2*edge)
    pixel_loss = F.binary_cross_entropy_with_logits(logits, foreground, reduction="none")
    return (pixel_loss * weight).sum() / weight.sum().clamp_min(1)


def assess(guide, truth, model, features, standard):
    before = quality(guide, truth)
    f = torch.from_numpy(features).unsqueeze(0).to("cuda",torch.float32) / 255
    with torch.inference_mode():
        logits = model(f)[0, 0].cpu().numpy()
    def native(values):
        return np.asarray(Image.fromarray(values).resize(guide.shape[::-1], Image.Resampling.BILINEAR))
    result = native(logits) > 0
    proposal_votes = (features[4:] >= 128).sum(0).astype(np.float32) / 10.
    confidence = native(proposal_votes)
    guarded = np.where(confidence <= .01, False, np.where(confidence >= .99, True, result))
    raw_vote = confidence > .5
    ref = reference_features(truth, guide)
    return before, {k: metrics(m, truth, before, ref) for k, m in (
        ("official",standard), ("vote_512",raw_vote), ("learned",result), ("learned_guarded",guarded))}


def run(plan_path, output, *, model_type=PixelFusion, loss_function=loss, measure=assess):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    plan = read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path, expected in plan["hashes"].items():
        if sha256(path) != expected:
            raise ValueError(f"Frozen input changed: {path}")
    start, process = monotonic(), psutil.Process()
    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    rng = random.Random(plan["seed"])

    def guard():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Fusion training exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise MemoryError("Fusion training exceeded process budget")

    cohorts = {"current": load_cases(read_json(Path(plan["confirmation"]))),
               "historical": read_json(Path(plan["historical"]))["records"]}
    test = cohorts["current"] + cohorts["historical"]
    locked = read_json(Path(plan["reserve_catalog"]))["cases"]
    setup = read_json(Path(plan["manual_train"]))
    real, missing = collect(setup, Path(setup["annotations"]), "train")
    if missing:
        raise ValueError("Missing genuine training gestures")
    additional = []
    if "assistant_train" in plan:
        additional = read_json(Path(plan["assistant_train"]))["records"]
        if not all(r["split"] == "train" and r["origin"] == "assistant_freehand_on_source" for r in additional):
            raise ValueError("Invalid assistant training gesture provenance")
        real += additional
    synthetic = [r for r in read_json(Path(plan["synthetic_train"]))["records"] if r["split"] == "train"]
    exclude = set(plan["excluded_groups"]) | {r["leakage_group"] for r in test+locked}
    selected = lambda row: row["leakage_group"] not in exclude and "6V1A9539" not in row["image"].upper()
    synthetic, real = list(filter(selected, synthetic)), list(filter(selected, real))
    for keys, opposite in ((("capture_id","source_sha256","leakage_group"),test),
                           (("capture_id","leakage_group"),locked)):
        for key in keys:
            if {r[key] for r in real+synthetic} & {r[key] for r in opposite}:
                raise ValueError(f"Overlap with an evaluation set: {key}")

    net = build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml", plan["large_weights"],device="cuda",
                     apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(net,max_hole_area=0,max_sprinkle_area=0)
    target = Path(plan["assets"])
    target.mkdir(parents=True, exist_ok=False)
    with torch.inference_mode():
        s, proof_s = prepare_train(synthetic,predictor,guard,plan["side"])
        h, proof_h = prepare_train(real,predictor,guard,plan["side"])
    if not s or not h:
        raise ValueError("Need both synthetic and genuine training gestures")
    print(f"Training with {len(proof_s)} synthetic and {len(proof_h)} hand-drawn gestures", flush=True)
    fusion = model_type().to("cuda")
    optimizer = torch.optim.AdamW(fusion.parameters(), lr=plan["learning_rate"])
    losses = []
    for step in range(1, plan["steps"]+1):
        guard()
        patches = [draw(h if (step+i)%3 == 0 else s, rng, plan["patch"]) for i in range(plan["batch"])]
        x, y = (np.stack(values) for values in zip(*patches))
        x = torch.from_numpy(x).to("cuda",torch.float32)/255
        y = torch.from_numpy(y).to("cuda").unsqueeze(1)
        value = loss_function(fusion(x), x, y)
        optimizer.zero_grad(set_to_none=True)
        value.backward()
        torch.nn.utils.clip_grad_norm_(fusion.parameters(),1,error_if_nonfinite=True)
        optimizer.step()
        losses.append(float(value.detach()))
        if step%128 == 0:
            print(f"{step}/{plan['steps']} {sum(losses[-128:])/128:.4f}", flush=True)
    checkpoint = target/"fusion.pt"
    torch.save(fusion.state_dict(), checkpoint)
    fusion.eval()
    del s,h
    previous = read_json(Path(plan["previous_result"]))
    records = {}

    def score(rgb, guide, labels, witness):
        with torch.inference_mode():
            features, standard = prepare(predictor,rgb,guide,guard,plan["side"])
        before, scores = measure(guide,labels,fusion,features,standard)
        if scores["official"] != witness:
            raise RuntimeError("Frozen SAM baseline changed")
        return before, scores

    for cohort, rows in cohorts.items():
        records[cohort] = []
        last = None
        for row, prior in zip(rows,previous["records"][cohort],strict=True):
            guard()
            if row["object_id"] != last:
                rgb, truth = read_object([row])
                last = row["object_id"]
            if (row["truth_sha256"],row["gesture_mask_sha256"]) != (prior["truth_sha256"],prior["gesture_sha256"]):
                raise RuntimeError("Development annotations changed")
            before, variants=score(rgb,raster(row),truth,prior["variants"]["official"])
            records[cohort].append({**{key:prior[key] for key in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                     "before":before,"variants":variants})
            print(f"{cohort} {len(records[cohort])}/{len(rows)}",flush=True)
    case = plan["diagnostic"]
    shape = (6959,4639)
    rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
    guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
    crop=bounding_crop(guide)
    x,y,_,_=case["view"]
    x0,y0,x1,y1=plan["arm_focus_xyxy"]
    focus = np.s_[y+y0-crop[0].start:y+y1-crop[0].start, x+x0-crop[1].start:x+x1-crop[1].start]
    truth=np.full(guide[crop].shape,128,np.uint8)
    with Image.open(plan["draft"]) as image:
        truth[focus]=np.asarray(image)[y0:y1,x0:x1]
    before,arm=score(rgb[crop],guide[crop],truth,previous["arm_9539"]["variants"]["official"])
    write_json(output, {"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                        "plan_sha256":sha256(plan_path),"training_synthetic":proof_s,"training_real":proof_h,
                        "parameters":sum(p.numel() for p in fusion.parameters()),"loss":losses,
                        "checkpoint_sha256":sha256(checkpoint),"records":records,
                        "summary":{key:summarize(rows,tuple(rows[0]["variants"])) for key,rows in records.items()},
                        "arm_9539":{"before":before,"variants":arm,"provisional_reference":True},
                        "reserved_test_opened":False,"seconds":monotonic()-start})


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
