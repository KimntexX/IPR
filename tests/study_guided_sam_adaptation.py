"""Adapt the SAM mask decoder to the raster of a contour or brush gesture."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
import random
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from torch.nn import functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from sam_photo_fit import mask_loss
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_mask import anchors, bounding_crop, improvement, panel, prompts, quality
from study_guided_sam_tiles import predict


def cached_training(rows, predictor, budget):
    cache = defaultdict(list)
    audit = []
    last = None
    for row in sorted(rows, key=lambda r: r["object_id"]):
        budget()
        if last != row["object_id"]:
            rgb, truth = read_object([row])
            last = row["object_id"]
        guide = raster(row)
        area = bounding_crop(guide)
        image, prompt, box = prompts(rgb[area], guide[area])
        points, kinds = anchors(prompt[0] > 0)
        if not ((kinds == 0).any() and (kinds == 1).any()):
            raise ValueError("Training gesture lacks usable automatic points")
        canvas = Image.new("L", (1024, 1024), 128)
        canvas.paste(Image.fromarray(truth[area]).resize((box[2]-box[0], box[3]-box[1]),
                                                        Image.Resampling.NEAREST), box[:2])
        label = np.array(canvas.resize((256, 256), Image.Resampling.NEAREST))
        if not (label == 255).any():
            continue
        with torch.no_grad():
            predictor.set_image(image)
            decoded_inputs = predictor._features
            features = tuple(f.detach().to("cpu", torch.float16) for f in
                             (*decoded_inputs["high_res_feats"], decoded_inputs["image_embed"]))
            predictor.reset_predictor()
        cache[row["capture_id"]].append((features, points, kinds, prompt, label))
        audit.append({key: row[key] for key in ("image", "capture_id", "object_id", "truth_sha256", "guide")})
    return cache, audit


def loss_for_sample(model, sample, device):
    features, points, kinds, prompt, truth = sample
    high0, high1, embedding = (f.to(device, torch.float32) for f in features)
    points = torch.from_numpy(points).to(device)[None]
    kinds = torch.from_numpy(kinds).to(device)[None]
    prompt = torch.from_numpy(prompt).to(device)[None]
    truth = torch.from_numpy(truth).to(device)[None, None]
    with torch.no_grad():
        sparse, dense = model.sam_prompt_encoder(points=(points, kinds), boxes=None, masks=prompt)
    logits, *_ = model.sam_mask_decoder(image_embeddings=embedding,
        image_pe=model.sam_prompt_encoder.get_dense_pe(), sparse_prompt_embeddings=sparse,
        dense_prompt_embeddings=dense, multimask_output=False, repeat_image=False,
        high_res_features=[high0, high1])
    known = truth != 128
    target = (truth == 255).float()
    near = F.max_pool2d(target, 9, stride=1, padding=4) + F.max_pool2d(-target, 9, stride=1, padding=4)
    weights = known * (1+2*near)
    boundary_bce = (F.binary_cross_entropy_with_logits(logits, target, reduction="none")
                    * weights).sum()/weights.sum().clamp_min(1)
    return .5*mask_loss(logits, truth).mean() + .5*boundary_bce


def assess(rows, predictor, assets, budget, render):
    metrics, gallery = [], []
    for row in rows:
        budget()
        rgb, truth = read_object([row])
        guide = raster(row)
        area = bounding_crop(guide)
        with torch.inference_mode():
            local = predict(predictor, rgb[area], guide[area])
        if local is None:
            raise ValueError("Missing whole-object prediction")
        full = guide.copy()
        full[area] = local
        scores = quality(full, truth)
        baseline = quality(guide, truth)
        scores["reduction"] = improvement(baseline, scores)
        name = Path(row["image"]).name
        metrics.append({"image": name, "object_id": row["object_id"], "guide": row["guide"],
                        "baseline": baseline, "scores": scores, "truth_sha256": row["truth_sha256"],
                        "gesture_sha256": row["gesture_mask_sha256"]})
        if render:
            gallery.append(f"<h2>{name} &middot; {row['guide']}</h2><section>"
                           + panel(assets, f"{row['object_id']}-{row['guide']}", rgb[area],
                                   {"Geste": guide[area], "Candidat": local, "Reference": truth[area] == 255})
                           + "</section>")
    return metrics, gallery


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for name, digest in plan["hashes"].items():
        if sha256(name) != digest:
            raise ValueError(f"Frozen input changed: {name}")
    start, process = monotonic(), psutil.Process()

    def budget():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Dense adaptation exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Dense adaptation exceeded process budget")

    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    rng = random.Random(plan["seed"])
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device=device,
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    model.requires_grad_(False)
    for name, parameter in model.sam_mask_decoder.named_parameters():
        if name.startswith(("transformer.", "output_upscaling.", "output_hypernetworks_mlps.")):
            parameter.requires_grad_(True)
    trainable = [p for p in model.parameters() if p.requires_grad]
    optimizer = torch.optim.AdamW(trainable, lr=plan["learning_rate"])
    setup = read_json(Path(plan["manual_train"]))
    genuine, missing = collect(setup, Path(setup["annotations"]), "train")
    if missing:
        raise ValueError("Missing training gestures")
    synthetic = [r for r in read_json(Path(plan["synthetic_train"]))["records"] if r["split"] == "train"]
    held = set(plan["excluded_groups"])
    eligible = lambda row: row["leakage_group"] not in held and "6V1A9539" not in row["image"].upper()
    genuine = list(filter(eligible, genuine))
    synthetic = list(filter(eligible, synthetic))
    compare = load_cases(read_json(Path(plan["confirmation"])))
    for key in ("capture_id", "leakage_group", "source_sha256"):
        if {r[key] for r in compare} & {r[key] for r in synthetic+genuine}:
            raise ValueError(f"Training shares {key} with comparison")
    references = read_json(Path(plan["baseline"]))["records"]
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    a, audit_a = cached_training(synthetic, predictor, budget)
    b, audit_b = cached_training(genuine, predictor, budget)
    if not a or not b:
        raise ValueError("Expected both genuine and simulated training gestures")
    print(f"Prepared {len(audit_a)} synthetic examples and {len(audit_b)} real examples", flush=True)
    records = {"0": [
        {key: row[key] for key in ("image", "guide", "object_id", "baseline", "truth_sha256", "gesture_sha256")} |
        {"scores": row["variants"]["mask_points"]} for row in references
    ]}
    losses, files = [], {}
    last_step = max(plan["milestones"])
    for step in range(1, last_step+1):
        budget()
        source = b if step % 3 == 0 else a
        sample = rng.choice(source[rng.choice(sorted(source))])
        loss = loss_for_sample(model, sample, device)
        optimizer.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(trainable, 1, error_if_nonfinite=True)
        optimizer.step()
        losses.append(float(loss.detach()))
        if step % 128 == 0:
            print(f"Step {step} loss={sum(losses[-128:])/128:.4f}", flush=True)
        if step in plan["milestones"]:
            checkpoint = assets/f"decoder-{step}.pt"
            torch.save(model.sam_mask_decoder.state_dict(), checkpoint)
            files[str(step)] = sha256(checkpoint)
            records[str(step)], gallery = assess(compare, predictor, assets, budget, step == last_step)
    case = plan["diagnostic"]
    shape = (6959, 4639)
    rgb = np.memmap(case["rgb"], dtype=np.uint8, mode="r", shape=(*shape, 3))
    guide = np.memmap(case["guide"], dtype=np.bool_, mode="r", shape=shape)
    area = bounding_crop(guide)
    with torch.inference_mode():
        diagnostic = predict(predictor, rgb[area], guide[area])
    gallery = ["<h2>6V1A9539 &middot; diagnostic</h2><section>"
               + panel(assets, "9539", rgb[area], {"Geste": guide[area], "Candidat": diagnostic}) + "</section>"] + gallery
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>Adaptation du modèle global</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>Adaptation du modèle global</h1>'
        + "".join(gallery) + "</html>", encoding="utf-8")
    summary = {}
    for step, rows in records.items():
        scores = [r["scores"]["reduction"] for r in rows if r["scores"]["reduction"] is not None]
        summary[step] = {"median_error_reduction": median(scores), "gestures_85": sum(v >= .85 for v in scores),
                         "regressions": sum(v < 0 for v in scores)}
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": records, "summary": summary,
                        "losses": losses, "trained_parameters": sum(p.numel() for p in trainable),
                        "checkpoints": files, "training_synthetic": audit_a, "training_real": audit_b,
                        "blind_set_opened": False, "seconds": monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    options = parser.parse_args()
    run(options.plan, options.result)
