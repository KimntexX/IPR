"""Measure the connected pieces of photometric additions on the development gestures."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_photometric_occlusion import predict
from study_guided_region_ceiling import disagreement_regions
from study_guided_sam_mask import improvement


CANDIDATES = ("all_additions", "whole_component_ceiling", "pixel_ceiling")


def inspect_components(additions, truth, before, size_edges):
    regions = disagreement_regions(additions.astype(np.uint8), truth, unanimous=2)
    groups = [{"min_area": edge, "regions": 0, "area": 0, "on_target": 0, "on_background": 0}
              for edge in size_edges]
    head = []
    ceiling_tp, ceiling_fp = 0, 0
    for _, size, true, false in sorted(regions, key=lambda region: region[1], reverse=True):
        group = next(group for group in reversed(groups) if size >= group["min_area"])
        group["regions"] += 1
        group["area"] += size
        group["on_target"] += true
        group["on_background"] += false
        if len(head) < 12:
            head.append({"area": size, "on_target": true, "on_background": false})
        if true > false:
            ceiling_tp += true
            ceiling_fp += false
    all_tp = sum(group["on_target"] for group in groups)
    all_fp = sum(group["on_background"] for group in groups)
    variants = {}
    for name, tp, fp in zip(CANDIDATES, (all_tp, ceiling_tp, all_tp), (all_fp, ceiling_fp, 0)):
        after = {"missing": before["missing"] - tp, "false_added": before["false_added"] + fp}
        variants[name] = {**after, "reduction": improvement(before, after),
                          "recovered_foreground": tp, "additional_background": fp}
    return variants, groups, head


def run(plan_path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, expected in plan["hashes"].items():
        if sha256(path) != expected:
            raise ValueError(f"Frozen input changed: {path}")
    cohorts = {"current": load_cases(read_json(Path(plan["confirmation"]))),
               "historical": read_json(Path(plan["historical"]))["records"]}
    previous = read_json(Path(plan["previous_result"]))["records"]
    process, start = psutil.Process(), monotonic()
    results = {}
    for cohort, rows in cohorts.items():
        results[cohort] = []
        last = None
        for row, prior in zip(rows, previous[cohort], strict=True):
            if monotonic() - start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4 * 1024**3:
                raise RuntimeError("Study exceeded resource budget")
            if (row["object_id"], row["guide"], row["truth_sha256"], row["gesture_mask_sha256"]) != (
                    prior["object_id"], prior["guide"], prior["truth_sha256"], prior["gesture_sha256"]):
                raise ValueError("Development case changed")
            before = prior["before"]
            variants = dict.fromkeys(CANDIDATES, {**before, "reduction": improvement(before, before)})
            groups, head = [], []
            if prior["condition"]["applied"]:
                if row["object_id"] != last:
                    rgb, truth = read_object([row])
                    last = row["object_id"]
                guide = raster(row)
                predictions, condition = predict(rgb, guide, 1)
                if not condition["applied"]:
                    raise RuntimeError("Photometric eligibility changed")
                added = predictions["photometric_add"] & ~guide
                variants, groups, head = inspect_components(added, truth, before, plan["size_classes"])
                original = metrics(guide | added, truth, before)
                if original != variants["all_additions"] or any(original[k] != prior["variants"]["unconstrained"][k] for k in original):
                    raise RuntimeError("Component audit did not reproduce the frozen addition")
            results[cohort].append({"image": prior["image"], "guide": row["guide"], "object_id": row["object_id"],
                                    "before": before, "truth_sha256": row["truth_sha256"],
                                    "gesture_sha256": row["gesture_mask_sha256"],
                                    "variants": variants, "components_by_size": groups, "largest_components": head})
            print(f"{cohort} {len(results[cohort])}/{len(rows)}: {len(groups) > 0}", flush=True)
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": results,
                        "summary": {key: summarize(rows, CANDIDATES) for key, rows in results.items()},
                        "reserved_test_opened": False, "seconds": monotonic() - start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
