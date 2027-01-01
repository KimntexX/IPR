"""Audit thin structures and border precision on the recorded development gestures."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_mask import bounding_crop, quality
from study_guided_sam_tiles import fuse, predict


def reference_features(labels, guide):
    target = labels == 255
    near_unknown = dilate(labels == 128, 5)
    core = ~dilate(~target, 5)
    return {
        "thin": target & ~dilate(core, 5) & ~near_unknown,
        "edge": target & dilate(~target, 1) & ~near_unknown,
        "far_omission": target & ~dilate(guide, 24),
        "known_boundary": ~near_unknown,
    }


def boundary_scores(mask, reference):
    edge = mask & dilate(~mask, 1) & reference["known_boundary"]
    expected = reference["edge"]
    result = {"thin_retained": int((mask & reference["thin"]).sum()),
              "thin_total": int(reference["thin"].sum()),
              "far_recovered": int((mask & reference["far_omission"]).sum()),
              "far_total": int(reference["far_omission"].sum()),
              "reference_border": int(expected.sum()), "predicted_border": int(edge.sum())}
    for radius in (2, 5):
        precision_matches = int((edge & dilate(expected, radius)).sum())
        recall_matches = int((expected & dilate(edge, radius)).sum())
        result[f"within_{radius}px"] = {"precision_matches": precision_matches, "recall_matches": recall_matches}
    return result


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

    def budget():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Border audit exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Border audit exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    network = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                         apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(network, max_hole_area=0, max_sprinkle_area=0)
    rows = load_cases(read_json(Path(plan["confirmation"])))
    baseline = {(r["object_id"],r["guide"]): r["variants"]["tiles_majority"]
                for r in read_json(Path(plan["tiles_baseline"]))["records"]}
    records, last = [], None
    with torch.inference_mode():
        for row in rows:
            budget()
            if last != row["object_id"]:
                rgb, labels = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            crop = bounding_crop(guide)
            image, local = rgb[crop], guide[crop]
            whole = predict(predictor, image, local)
            if whole is None:
                raise ValueError("Missing global proposal")
            selected = fuse(image, whole, predictor, budget)[0]["tiles_majority"]
            tiled = guide.copy()
            tiled[crop] = selected
            counts = quality(tiled, labels)
            expected = baseline[row["object_id"], row["guide"]]
            if any(value != expected[key] for key, value in counts.items()):
                raise ValueError("Tiled result differs from the frozen campaign")
            sam = guide.copy()
            sam[crop] = whole
            reference = reference_features(labels, guide)
            variants = {name: boundary_scores(mask, reference) for name, mask in
                        (("gesture", guide), ("global", sam), ("tiles_majority", tiled))}
            records.append({"image": Path(row["image"]).name, "category": row["category"],
                            "object_id": row["object_id"], "guide": row["guide"],
                            "gesture_sha256": row["gesture_mask_sha256"], "truth_sha256": row["truth_sha256"],
                            "variants": variants})
            print(f"{len(records)}/{len(rows)}", flush=True)
    summary = {}
    for method in records[0]["variants"]:
        data = [r["variants"][method] for r in records]
        med = {}
        for field, total in (("thin_retained", "thin_total"), ("far_recovered", "far_total")):
            values = [r[field]/r[total] for r in data if r[total]]
            med[field] = median(values) if values else None
        for radius in (2, 5):
            band = f"within_{radius}px"
            for field, total in (("precision_matches", "predicted_border"), ("recall_matches", "reference_border")):
                values = [r[band][field]/r[total] for r in data if r[total]]
                med[f"{band}_{field}"] = median(values) if values else None
        summary[method] = med
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": records, "summary": summary,
                        "blind_set_opened": False, "seconds": monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    options = parser.parse_args()
    run(options.plan, options.result)
