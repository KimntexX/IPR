"""Audit diverse outputs of the frozen SAM decoder from one real gesture."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import anchors, bounding_crop, prompts, quality


def prompt_variants(coarse, box):
    points, labels = anchors(coarse[0] > 0)
    left, top, right, bottom = box
    def inside(points):
        return ((points[:, 0] >= left) & (points[:, 0] < right)
                & (points[:, 1] >= top) & (points[:, 1] < bottom))
    positive = (labels == 1) & inside(points)
    outer, outer_labels = anchors(dilate(coarse[0] > 0, 10))
    negative = (outer_labels == 0) & inside(outer)
    return (
        ("official", coarse, points, labels, False),
        ("multimask", coarse, points, labels, True),
        ("weak_mask", coarse * .25, np.concatenate((points[positive], outer[negative])),
         np.concatenate((labels[positive], outer_labels[negative])), True),
        ("foreground_only", coarse * .25, points[positive], labels[positive], True),
    )


def proposal_metrics(predictor, rgb, guide, guard, truth):
    image, coarse, box = prompts(rgb, guide)
    initial = quality(guide, truth)
    details = reference_features(truth, guide)
    protected_fg = ~dilate(~guide, 96)
    protected_bg = ~dilate(guide, 192)
    predictor.set_image(image)
    best_rank = -np.inf
    best, baseline = guide, guide
    union, common = guide.copy(), guide.copy()
    votes = np.zeros(guide.shape, np.uint8)
    variants, proposals, count = {}, [], 0
    try:
        for family, mask, points, labels, multi in prompt_variants(coarse, box):
            guard()
            if not (labels == 1).any():
                continue
            logits, confidence, _ = predictor.predict(
                mask_input=mask, point_coords=points, point_labels=labels,
                multimask_output=multi, return_logits=True)
            if not np.isfinite(logits).all() or not np.isfinite(confidence).all():
                raise RuntimeError("Nonfinite proposal")
            for index, (values, score) in enumerate(zip(logits, confidence, strict=True)):
                resampled = Image.fromarray(values).crop(box).resize(guide.shape[::-1], Image.Resampling.BILINEAR)
                prediction = np.asarray(resampled) > 0
                name = f"{family}_{index}"
                proposals.append({"id": name, "internal_score": float(score),
                                  **metrics(prediction, truth, initial, details)})
                union |= prediction
                common &= prediction
                votes += prediction
                count += 1
                if family == "official":
                    baseline = prediction
                fg_loss = ((~prediction & protected_fg).sum() / max(1, protected_fg.sum()))
                bg_spill = ((prediction & protected_bg).sum() / max(1, prediction.sum()))
                rank = score - fg_loss - bg_spill
                if rank > best_rank:
                    best_rank, selected, best = rank, name, prediction
    finally:
        predictor.reset_predictor()
    if count != 10:
        raise ValueError(f"Expected all ten proposals, computed {count}")
    for name, mask in (("official", baseline), ("selected", best),
                       ("median_vote", np.where(2 * votes == count, baseline, 2 * votes > count)),
                       ("pixel_ceiling", (union & (truth == 255)) | common)):
        variants[name] = metrics(mask, truth, initial, details)
    return initial, variants, proposals, selected


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    start, process = monotonic(), psutil.Process()

    def guard():
        if monotonic() - start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Study exceeded time or RAM budget")
        if process.memory_info().rss > 4 * 1024**3 or torch.cuda.memory_allocated() > 5 * 1024**3:
            raise MemoryError("Study exceeded process budget")

    model = build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml", plan["large_weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    cohorts = {"current": load_cases(read_json(Path(plan["confirmation"]))),
               "historical": read_json(Path(plan["historical"]))["records"]}
    results = {}
    with torch.inference_mode():
        for cohort, rows in cohorts.items():
            results[cohort] = []
            previous = None
            for row in rows:
                guard()
                if row["object_id"] != previous:
                    rgb, truth = read_object([row])
                    previous = row["object_id"]
                guide = raster(row)
                before, variants, proposals, selected = proposal_metrics(predictor, rgb, guide, guard, truth)
                results[cohort].append({"image": Path(row["image"]).name, "object_id": row["object_id"],
                                        "guide": row["guide"], "truth_sha256": row["truth_sha256"],
                                        "gesture_sha256": row["gesture_mask_sha256"], "before": before,
                                        "variants": variants, "proposals": proposals, "selected": selected})
                print(f"{cohort} {len(results[cohort])}/{len(rows)}", flush=True)
        raw = plan["diagnostic"]
        shape = (6959, 4639)
        image = np.memmap(raw["rgb"], dtype=np.uint8, mode="r", shape=(*shape, 3))
        guide = np.memmap(raw["guide"], dtype=np.bool_, mode="r", shape=shape)
        crop = bounding_crop(guide)
        view_x, view_y, _, _ = raw["view"]
        x0, y0, x1, y1 = plan["arm_focus_xyxy"]
        area = np.s_[view_y+y0-crop[0].start:view_y+y1-crop[0].start,
                     view_x+x0-crop[1].start:view_x+x1-crop[1].start]
        focus_only = np.full(guide[crop].shape, 128, dtype=np.uint8)
        with Image.open(plan["draft"]) as reference:
            focus_only[area] = np.asarray(reference)[y0:y1, x0:x1]
        before, variants, proposals, selected = proposal_metrics(predictor, image[crop], guide[crop], guard, focus_only)
        arm = {"before": before, "variants": variants, "proposals": proposals, "selected": selected,
               "provisional_reference": True}
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": results, "arm_9539": arm,
                        "summary": {key: summarize(rows, tuple(rows[0]["variants"])) for key, rows in results.items()},
                        "reserved_test_opened": False, "seconds": monotonic() - start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
