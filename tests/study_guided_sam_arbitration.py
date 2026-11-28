"""Learn pixel arbitration only where the frozen guided proposals disagree."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch
from torch import nn
from torch.nn import functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_coverage import mask_candidates
from study_guided_sam_mask import bounding_crop, improvement, quality


ARMS = ("global", "far_background", "box_and_points", "lifted_shadows", "tiles_majority", "tight", "adapted")


def agreement_bounds(guide, candidates):
    possible_fg, possible_bg = guide.copy(), ~guide
    for name in ARMS:
        mask = candidates[name]
        possible_fg |= mask
        possible_bg |= ~mask
    return possible_fg, possible_bg


def descriptors(rgb, guide, candidates):
    base = candidates["tiles_majority"]
    # Distances in native pixels remain informative along noses, branches and fingers.
    rings = []
    for mask in (guide, base):
        inside, outside = ~mask, mask
        rings.extend((~dilate(inside, 8), ~dilate(outside, 8),
                      ~dilate(inside, 32), ~dilate(outside, 32)))
    pil_rgb = rgb.astype(np.float32)/255
    luma = pil_rgb @ np.array([.2126,.7152,.0722], dtype=np.float32)
    return [guide, *(candidates[name] for name in ARMS), *rings], pil_rgb, luma


def dense_features(context, ys, xs):
    masks, rgb, luma = context
    height, width = luma.shape
    h1, w1 = height-1, width-1
    sub = [m[ys, xs].astype(np.float32) for m in masks]
    color = rgb[ys, xs]
    sub.extend((color[:, 0], color[:, 1], color[:, 2], color[:, 0]-color[:, 1], color[:, 2]-color[:, 1]))
    # Brightness and texture at two scales. Keep orientation explicit for the local boundary.
    for step in (2, 8):
        upper = luma[np.maximum(ys-step,0),xs]
        lower = luma[np.minimum(ys+step,h1),xs]
        left = luma[ys,np.maximum(xs-step,0)]
        right = luma[ys,np.minimum(xs+step,w1)]
        average = .25*(upper+lower+left+right)
        sub.extend((upper-lower, left-right, luma[ys,xs]-average,
                    np.maximum.reduce((upper, lower, left, right))-np.minimum.reduce((upper, lower, left, right))))
    width_normalizer, height_normalizer = max(1,w1), max(1,h1)
    sub.extend((xs/width_normalizer, ys/height_normalizer))
    return np.column_stack(sub).astype(np.float32)


def sample(row, rgb, truth, predictor, base, adapted, plan, rng, budget):
    guide = raster(row)
    crop = bounding_crop(guide)
    rgb, truth, guide = rgb[crop], truth[crop], guide[crop]
    candidates = mask_candidates(rgb, guide, predictor, budget, plan, base, adapted)
    possible_fg, possible_bg = agreement_bounds(guide, candidates)
    valid = possible_fg & possible_bg & (truth != 128)
    primary = candidates["tiles_majority"]
    correct = (truth == 255) == primary
    stable = np.flatnonzero(valid & correct)
    incorrect = np.flatnonzero(valid & ~correct)
    n = plan["points_per_kind"]
    if not stable.size and not incorrect.size:
        return None

    def draw(indices):
        return rng.choice(indices, size=min(len(indices), n), replace=False)

    keep_samples, change_samples = draw(stable), draw(incorrect)
    y, x = np.unravel_index(np.r_[keep_samples, change_samples], truth.shape)
    weights = np.r_[np.full(keep_samples.size, stable.size/max(1, keep_samples.size)),
                    np.full(change_samples.size, incorrect.size/max(1, change_samples.size))]
    weights = (weights/weights.mean()).astype(np.float32)
    return (dense_features(descriptors(rgb, guide, candidates), y, x),
            (truth[y,x] == 255).astype(np.float32), weights, len(stable), len(incorrect))


def train_pool(rows, predictor, base, adapted, plan, rng, budget, label):
    pool = defaultdict(list)
    last = None
    audit = []
    for index, row in enumerate(sorted(rows, key=lambda r: r["object_id"]), 1):
        budget()
        if last != row["object_id"]:
            rgb, truth = read_object([row])
            last = row["object_id"]
        patches = sample(row, rgb, truth, predictor, base, adapted, plan, rng, budget)
        if patches is not None:
            pool[row["capture_id"]].append(patches[:3])
            audit.append({"object_id": row["object_id"], "capture_id": row["capture_id"],
                          "truth_sha256": row["truth_sha256"], "guide": row["guide"],
                          "domain_disagreement_correct": patches[3], "domain_disagreement_incorrect": patches[4],
                          "sample_count": len(patches[1])})
        if index % 5 == 0 or index == len(rows):
            print(f"{label} prepared {index}/{len(rows)}", flush=True)
    return pool, audit


def predict_arbiter(model, rgb, guide, candidates, device, budget):
    primary = candidates["tiles_majority"]
    fg, bg = agreement_bounds(guide, candidates)
    arms = {name: primary.copy() for name in ("free", "p75", "p90")}
    y, x = np.nonzero(fg & bg)
    context = descriptors(rgb, guide, candidates)
    for index in range(0, len(y), 65536):
        budget()
        ys, xs = y[index:index+65536], x[index:index+65536]
        data = torch.from_numpy(dense_features(context, ys, xs)).to(device)
        with torch.inference_mode():
            p = model(data)[:,0].sigmoid().cpu().numpy()
        for (name, mask), threshold in zip(arms.items(), (.5, .75, .90)):
            change = (p >= threshold) | (p <= 1-threshold)
            mask[ys[change],xs[change]] = p[change] >= .5
    return arms


def assess(rows, mlp, predictor, base, adapted, plan, device, budget):
    records = []
    last = None
    for row in rows:
        budget()
        if last != row["object_id"]:
            rgb, truth = read_object([row])
            last = row["object_id"]
        guide = raster(row)
        crop = bounding_crop(guide)
        candidates = mask_candidates(rgb[crop], guide[crop], predictor, budget, plan, base, adapted)
        predicted = predict_arbiter(mlp, rgb[crop], guide[crop], candidates, device, budget)
        original = quality(guide, truth)
        metrics = {}
        for name, mask in {"tiles_majority": candidates["tiles_majority"], **predicted}.items():
            full = guide.copy()
            full[crop] = mask
            scores = quality(full, truth)
            scores["reduction"] = improvement(original, scores)
            metrics[name] = scores
        records.append({"image": Path(row["image"]).name, "object_id": row["object_id"], "guide": row["guide"],
                        "truth_sha256": row["truth_sha256"], "gesture_sha256": row["gesture_mask_sha256"],
                        "baseline": original, "variants": metrics})
        print(f"Evaluation {len(records)}/{len(rows)}", flush=True)
    return records


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    start, process = monotonic(), psutil.Process()
    peak_ram = 0

    def budget():
        nonlocal peak_ram
        peak_ram = max(peak_ram, process.memory_info().rss)
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Arbitration trial exceeded time or RAM budget")
        if peak_ram > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Arbitration trial exceeded process budget")

    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    rng = np.random.default_rng(plan["seed"])
    device = torch.device("cuda")
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device=device,
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    base = {name: f.detach().cpu().clone() for name, f in model.sam_mask_decoder.state_dict().items()}
    adapted = torch.load(plan["decoder"], weights_only=True, map_location="cpu")
    setup = read_json(Path(plan["manual_train"]))
    real, missing = collect(setup, Path(setup["annotations"]), "train")
    if missing:
        raise ValueError("Missing training gestures")
    simulated = [r for r in read_json(Path(plan["synthetic_train"]))["records"] if r["split"] == "train"]
    excluded = set(plan["excluded_groups"])
    sim = [r for r in simulated if r["leakage_group"] not in excluded]
    real = [r for r in real if r["leakage_group"] not in excluded]
    compare = load_cases(read_json(Path(plan["confirmation"])))
    for key in ("capture_id", "leakage_group", "source_sha256"):
        if {r[key] for r in compare} & {r[key] for r in sim+real}:
            raise ValueError(f"Training shares {key} with comparison")
    if any("6V1A9539" in r["image"].upper() for r in sim+real):
        raise ValueError("Arm diagnostic unexpectedly present in training")
    with torch.inference_mode():
        a, audit_a = train_pool(sim, predictor, base, adapted, plan, rng, budget, "Simulated")
        b, audit_b = train_pool(real, predictor, base, adapted, plan, rng, budget, "Real")
    if len(a) < 4 or len(b) < 2:
        raise ValueError("Insufficient distinct scenes for grouped sampling")
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    feature_count = next(iter(a.values()))[0][0].shape[1]
    mlp = nn.Sequential(nn.Linear(feature_count, 32), nn.SiLU(), nn.Linear(32, 32), nn.SiLU(),
                        nn.Linear(32, 1)).to(device)
    adam = torch.optim.AdamW(mlp.parameters(), lr=.002)
    losses = []
    for step in range(plan["steps"]):
        budget()
        examples = []
        for data, count in ((a, 4), (b, 2)):
            for key in rng.choice(sorted(data), count, replace=False):
                x, y, weights = data[key][rng.integers(len(data[key]))]
                selected = rng.choice(len(y), 192, replace=len(y) < 192)
                examples.append((x[selected], y[selected], weights[selected]))
        X, Y, weights = (torch.from_numpy(np.concatenate(v)).to(device) for v in zip(*examples))
        predicted = mlp(X)[:,0]
        loss = F.binary_cross_entropy_with_logits(predicted, Y, weight=weights)
        adam.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(mlp.parameters(), 1, error_if_nonfinite=True)
        adam.step()
        losses.append(float(loss.detach()))
        if (step+1) % 128 == 0:
            print(f"Training {step+1}/{plan['steps']} loss={sum(losses[-128:])/128:.4f}", flush=True)
    checkpoint = assets/"arbiter.pt"
    torch.save(mlp.state_dict(), checkpoint)
    records = assess(compare, mlp.eval(), predictor, base, adapted, plan, device, budget)
    baseline = {(r["object_id"],r["guide"]): r["variants"]["tiles_majority"]
                for r in read_json(Path(plan["tiles_baseline"]))["records"]}
    if any(r["variants"]["tiles_majority"] != baseline[r["object_id"],r["guide"]] for r in records):
        raise ValueError("Frozen tiled baseline changed")
    summary = {}
    for method in records[0]["variants"]:
        scores = [r["variants"][method]["reduction"] for r in records if r["variants"][method]["reduction"] is not None]
        summary[method] = {"median_error_reduction": median(scores), "gestures_85": sum(v >= .85 for v in scores),
                           "regressions": sum(v < 0 for v in scores)}
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "checkpoint_sha256": sha256(checkpoint),
                        "records": records, "summary": summary, "training_synthetic": audit_a,
                        "training_real": audit_b, "losses": losses, "blind_set_opened": False,
                        "seconds": monotonic()-start, "peak_ram_bytes": peak_ram})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    options = parser.parse_args()
    run(options.plan, options.result)
