"""Protect thin guide structures during tiled cutout refinement."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch
from PIL import Image

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def protect(guide, mask, radius):
    core = ~dilate(~guide, radius)
    thin = guide & ~dilate(core, radius)
    near = dilate(mask, 6)
    return {"tiled": mask, "keep_thin": mask | thin, "keep_nearby_thin": mask | (thin & near)}


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for filename, digest in plan["hashes"].items():
        if sha256(filename) != digest:
            raise ValueError(f"Frozen input changed: {filename}")
    begin, process = monotonic(), psutil.Process()

    def guard():
        if monotonic()-begin > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Trial exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Trial exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)

    def masks(rgb, guide):
        region = bounding_crop(guide)
        local = predict(predictor, rgb[region], guide[region])
        if local is None:
            raise ValueError("Missing global proposal")
        tiled = fuse(rgb[region], local, predictor, guard)[0]["tiles_majority"]
        for name, candidate in protect(guide[region], tiled, plan["thin_radius"]).items():
            result = guide.copy()
            result[region] = candidate
            yield name, result

    old = read_json(Path(plan["tiles_baseline"]))["records"]
    witness = {(r["object_id"],r["guide"]):r["variants"]["tiles_majority"] for r in old}
    rows = load_cases(read_json(Path(plan["confirmation"])))
    records, last = [], None
    with torch.inference_mode():
        for row in rows:
            guard()
            if last != row["object_id"]:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            score = quality(guide, truth)
            features = reference_features(truth, guide)
            variants = {}
            for name, mask in masks(rgb, guide):
                counts = quality(mask, truth)
                expected = witness[row["object_id"],row["guide"]]
                if name == "tiled" and any(value != expected[key] for key, value in counts.items()):
                    raise ValueError("Frozen tiled baseline changed")
                variants[name] = {**counts, "reduction": improvement(score, counts),
                                  "detail": boundary_scores(mask, features)}
            records.append({"image": Path(row["image"]).name, "object_id": row["object_id"], "guide": row["guide"],
                            "truth_sha256": row["truth_sha256"], "gesture_sha256": row["gesture_mask_sha256"],
                            "baseline": score, "variants": variants})
            print(f"{len(records)}/{len(rows)}", flush=True)
        del rgb, truth, features, guide, mask
        case = plan["diagnostic"]
        shape = (6959,4639)
        rgb = np.memmap(case["rgb"], dtype=np.uint8, mode="r", shape=(*shape,3))
        guide = np.memmap(case["guide"], dtype=np.bool_, mode="r", shape=shape)
        x0, y0, _, _ = case["view"]
        fx0, fy0, fx1, fy1 = plan["arm_focus_xyxy"]
        focus = np.s_[y0+fy0:y0+fy1,x0+fx0:x0+fx1]
        with Image.open(plan["draft"]) as image:
            reference = np.asarray(image)[fy0:fy1,fx0:fx1]
        missed = (reference == 255) & ~guide[focus]
        arm = {}
        for name, mask in masks(rgb, guide):
            arm[name] = {"missing_recovered": int((mask[focus]&missed).sum()),
                         "background_added": int((mask[focus]&~guide[focus]&(reference==0)).sum())}
    summary = {}
    for mode in records[0]["variants"]:
        measurements = [r["variants"][mode] for r in records]
        scores = [r["reduction"] for r in measurements if r["reduction"] is not None]
        detail = [r["detail"] for r in measurements if r["detail"]["thin_total"]]
        summary[mode] = {"median_error_reduction": median(scores), "gestures_85": sum(s >= .85 for s in scores),
                         "regressions": sum(s < 0 for s in scores),
                         "thin_retained_median": median(d["thin_retained"]/d["thin_total"] for d in detail)}
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": records, "summary": summary,
                        "arm": {"reference_reviewed": False, "missing": int(missed.sum()), "variants": arm},
                        "blind_set_opened": False, "seconds": monotonic()-begin})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    options = parser.parse_args()
    run(options.plan, options.result)
