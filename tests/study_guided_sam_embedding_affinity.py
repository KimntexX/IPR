"""Use the frozen image encoder to decide among SAM proposals."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
import torch.nn.functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, prompts, quality
from study_guided_sam_multi_proposal import prompt_variants


def anchor_similarity(embeddings, anchors, k):
    """Average similarities to the nearest seeds without an image-wide pair matrix."""
    seeds = embeddings[anchors.reshape(-1)]
    if len(seeds) < k:
        return None
    if len(seeds) > 256:
        seeds = seeds[torch.linspace(0, len(seeds)-1, 256, device=seeds.device).long()]
    return (embeddings @ seeds.T).topk(k, dim=1).values.mean(1)


def affinity(features, core, background, k):
    count, h, w = features.shape
    centers = features.reshape(count, -1).T
    normalized = F.normalize(centers - centers.mean(0), dim=1)
    fg = anchor_similarity(normalized, core, k)
    bg = anchor_similarity(normalized, background, k)
    if fg is None or bg is None:
        return np.zeros((h,w), np.float32), False
    return (fg-bg).reshape(h,w).cpu().numpy(), True


def propose(predictor, rgb, guide, evidence_threshold, feedback=None):
    padded, coarse, box = prompts(rgb, guide)
    counts = np.zeros(padded.shape[:2], np.uint8)
    predictor.set_image(padded)
    try:
        embedding = predictor.get_image_embedding()[0]
        for name, mask, points, labels, multi in prompt_variants(coarse, box):
            out, q, _ = predictor.predict(mask_input=mask, point_coords=points,
                                         point_labels=labels, multimask_output=multi, return_logits=True)
            if not np.isfinite(out).all() or not np.isfinite(q).all():
                raise ValueError("Invalid proposal")
            counts += (out > 0).sum(0, dtype=np.uint8)
            if name == "official":
                base = out[0]
        left, top, right, bottom = box
        gh, gw = embedding.shape[1:]
        area = np.s_[top:bottom, left:right]
        vote_small = np.asarray(Image.fromarray(counts.astype(np.float32)/10).resize((gw,gh), Image.Resampling.BOX))
        gesture = Image.new("L", (1024,1024))
        gesture.paste(Image.fromarray(guide).resize((right-left,bottom-top),Image.Resampling.BOX).convert("L"),(left,top))
        gesture_small = np.asarray(gesture.resize((gw,gh),Image.Resampling.BOX),dtype=np.float32)/255
        valid = np.zeros((1024,1024),np.uint8)
        valid[area] = 255
        inside = np.asarray(Image.fromarray(valid).resize((gw,gh),Image.Resampling.BOX)) == 255
        fg = inside & (gesture_small >= .95) & (vote_small >= .90)
        bg = inside & (gesture_small <= .05) & (vote_small <= .10)
        evidence, ok = affinity(embedding, torch.as_tensor(fg,device=embedding.device),
                                torch.as_tensor(bg,device=embedding.device), 5)
        extra, extra_audit = ({}, {}) if feedback is None else feedback(
            predictor, coarse, box, vote_small, gesture_small, inside, evidence, ok, evidence_threshold)
    finally:
        predictor.reset_predictor()

    def native(values):
        return np.asarray(Image.fromarray(values).resize(guide.shape[::-1], Image.Resampling.BILINEAR))

    evidence = np.asarray(Image.fromarray(evidence).resize((1024,1024), Image.Resampling.BILINEAR))[area]
    difference = native(evidence)
    votes = native(counts[area].astype(np.float32)/10)
    standard = native(base[area]) > 0
    median = (votes > .5) | ((votes==.5) & standard)
    plus = (difference > evidence_threshold) & (votes > .01)
    minus = (difference < -evidence_threshold) & (votes < .99)
    result = {"official":standard, "vote":median, "semantic_add":median | plus,
              "semantic_remove":median & ~minus, "semantic_both":(median | plus) & ~minus}
    result.update({name: native(logit[area]) > 0 for name, logit in extra.items()})
    return result, {"active":ok, "fg_seeds":int(fg.sum()),"bg_seeds":int(bg.sum()),**extra_audit}


def run(plan_path, output, *, feedback=None):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, expected in plan["hashes"].items():
        if sha256(path) != expected:
            raise ValueError(f"Frozen input changed: {path}")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    started, process = monotonic(), psutil.Process()

    def guard():
        if monotonic()-started > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Study exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise MemoryError("Study exceeded process budget")

    net = build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device="cuda",
                     apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(net,max_hole_area=0,max_sprinkle_area=0)
    witness = read_json(Path(plan["previous_result"]))
    cohorts = {"current":load_cases(read_json(Path(plan["confirmation"]))),
               "historical":read_json(Path(plan["historical"]))["records"]}
    records = {}

    def score(rgb, guide, truth, baseline):
        first = quality(guide, truth)
        masks, audit = propose(predictor,rgb,guide,plan["similarity_margin"],feedback)
        reference = reference_features(truth,guide)
        variants = {name:metrics(mask,truth,first,reference) for name,mask in masks.items()}
        if variants["official"] != baseline:
            raise RuntimeError("Frozen standard result changed")
        return first, variants, audit

    with torch.inference_mode():
        for group, rows in cohorts.items():
            records[group] = []
            last = None
            for row, prior in zip(rows,witness["records"][group],strict=True):
                guard()
                if row["object_id"] != last:
                    rgb,truth = read_object([row])
                    last = row["object_id"]
                if (row["truth_sha256"],row["gesture_mask_sha256"]) != (prior["truth_sha256"],prior["gesture_sha256"]):
                    raise ValueError("Development data changed")
                first, variants, audit = score(rgb,raster(row),truth,prior["variants"]["official"])
                records[group].append({**{k:prior[k] for k in ("object_id","image","guide","truth_sha256","gesture_sha256")},
                                       "before":first,"evidence":audit,"variants":variants})
                print(f"{group} {len(records[group])}/{len(rows)}",flush=True)
        case = plan["diagnostic"]
        dims = (6959,4639)
        rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*dims,3))
        guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=dims)
        crop = bounding_crop(guide)
        x,y,_,_ = case["view"]
        x0,y0,x1,y1 = plan["arm_focus_xyxy"]
        focus = np.s_[y+y0-crop[0].start:y+y1-crop[0].start, x+x0-crop[1].start:x+x1-crop[1].start]
        truth = np.full(guide[crop].shape,128,np.uint8)
        with Image.open(plan["draft"]) as image:
            truth[focus] = np.asarray(image)[y0:y1,x0:x1]
        first, variants, audit = score(rgb[crop],guide[crop],truth,witness["arm_9539"]["variants"]["official"])
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,
                       "summary":{c:summarize(rows,tuple(rows[0]["variants"])) for c,rows in records.items()},
                       "arm_9539":{"before":first,"variants":variants,"evidence":audit,"provisional_reference":True},
                       "reserved_test_opened":False,"seconds":monotonic()-started})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
