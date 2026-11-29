"""Compare whole-object prompts and bound the benefit of selecting their pixels."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_mask import anchors, bounding_crop, improvement, panel, prompts, quality


def infer(predictor, rgb, guide):
    image, coverage, resize_box = prompts(rgb, guide)
    low = coverage[0] > 0
    base_points, base_labels = anchors(low)
    # Move negative points away from the gesture to leave room for omitted parts.
    expanded_points, expanded_labels = anchors(dilate(low, 14))
    positive = base_labels == 1
    negative = expanded_labels == 0
    far_points = np.concatenate((base_points[positive], expanded_points[negative]))
    far_labels = np.concatenate((base_labels[positive], expanded_labels[negative]))
    if min((base_labels == 1).sum(), (base_labels == 0).sum(),
           (far_labels == 1).sum(), (far_labels == 0).sum()) == 0:
        raise ValueError("Insufficient points in the whole-object crop")
    left, top, right, bottom = resize_box
    y, x = np.nonzero(low)
    box = np.array([max(left, 4*x.min()-48), max(top, 4*y.min()-48),
                    min(right-1, 4*x.max()+51), min(bottom-1, 4*y.max()+51)], dtype=np.float32)
    rgb_lut = np.round((np.arange(256, dtype=np.float32)/255)**.70*255).astype(np.uint8)
    result = {}
    for name, pixels, points, labels, mask, box_input in (
        ("global", image, base_points, base_labels, coverage, None),
        ("far_background", image, far_points, far_labels, coverage, None),
        ("box_and_points", image, far_points, far_labels, None, box),
        ("lifted_shadows", rgb_lut[image], base_points, base_labels, coverage, None),
    ):
        if name in {"global", "lifted_shadows"}:
            predictor.set_image(pixels)
        generated, scores, _ = predictor.predict(point_coords=points, point_labels=labels, box=box_input,
                                                  mask_input=mask, multimask_output=False, return_logits=True)
        if not np.isfinite(generated).all() or not np.isfinite(scores).all():
            raise ValueError("Nonfinite SAM prediction")
        logits = Image.fromarray(generated[0]).crop(resize_box).resize(guide.shape[::-1], Image.Resampling.BILINEAR)
        result[name] = np.asarray(logits) > 0
    predictor.reset_predictor()
    result["majority_keep_global"] = (
        np.count_nonzero(np.stack(tuple(result.values())), axis=0) + result["global"] >= 3
    )
    return result


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for name, digest in plan["hashes"].items():
        if sha256(name) != digest:
            raise ValueError(f"Frozen input changed: {name}")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    rows = load_cases(read_json(Path(plan["confirmation"])))
    baseline = read_json(Path(plan["baseline"]))["records"]
    witnesses = {(row["object_id"], row["guide"]): row["variants"]["mask_points"] for row in baseline}
    records, cards = [], []
    start, process = monotonic(), psutil.Process()
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    with torch.inference_mode():
        for row in rows:
            if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
                raise RuntimeError("Prompt trial exceeded its time or RAM budget")
            if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
                raise MemoryError("Prompt trial exceeded its process budget")
            rgb, labels = read_object([row])
            guide = raster(row)
            area = bounding_crop(guide)
            proposals = infer(predictor, rgb[area], guide[area])
            initial = quality(guide, labels)
            variants = {}
            for name, mask in proposals.items():
                full = guide.copy()
                full[area] = mask
                variants[name] = quality(full, labels)
            expected = witnesses[row["object_id"], row["guide"]]
            if any(value != expected[key] for key, value in variants["global"].items()):
                raise ValueError("Global reference counts changed")
            # The reference is used only to quantify an optimistic per-pixel bound.
            any_foreground = guide.copy()
            any_background = ~guide
            any_foreground[area] |= np.logical_or.reduce(tuple(proposals.values()))
            any_background[area] |= ~np.logical_and.reduce(tuple(proposals.values()))
            variants["pixel_oracle"] = {
                "missing": int(np.count_nonzero((labels == 255) & ~any_foreground)),
                "false_added": int(np.count_nonzero((labels == 0) & ~any_background)),
            }
            for scores in variants.values():
                scores["reduction"] = improvement(initial, scores)
            name = Path(row["image"]).name
            records.append({"image": name, "object_id": row["object_id"], "guide": row["guide"],
                            "category": row["category"], "baseline": initial, "variants": variants,
                            "gesture_sha256": row["gesture_mask_sha256"], "truth_sha256": row["truth_sha256"]})
            if name == "6V1A9238-2.jpg":
                cards.append(f"<h2>{name} &middot; {row['guide']}</h2><section>"
                             + panel(assets, row["guide"], rgb[area],
                                     {"Guide": guide[area], **proposals, "Reference": labels[area] == 255})
                             + "</section>")
            print(f"{len(records)}/{len(rows)} {name} {row['guide']}", flush=True)
    summary = {}
    for method in records[0]["variants"]:
        scores = [row["variants"][method]["reduction"] for row in records]
        scores = [value for value in scores if value is not None]
        summary[method] = {"median_error_reduction": median(scores), "gestures_85": sum(v >= .85 for v in scores),
                           "regressions": sum(v < 0 for v in scores)}
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>Contrôle du ciel</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>Contrôle du ciel</h1>'
        + "".join(cards) + "</html>", encoding="utf-8")
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": records, "summary": summary,
                        "blind_set_opened": False, "seconds": monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
