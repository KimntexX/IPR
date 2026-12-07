"""Check whether surrounding occlusions identify credible photometric additions."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_photometric_occlusion import predict
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import improvement, quality


def translated_or(target, source, dy, dx):
    """Combine one translation without wraparound at the image boundaries."""
    height, width = target.shape
    if abs(dy) >= height or abs(dx) >= width:
        return
    dst_y = slice(max(dy, 0), height + min(dy, 0))
    dst_x = slice(max(dx, 0), width + min(dx, 0))
    src_y = slice(max(-dy, 0), height - max(dy, 0))
    src_x = slice(max(-dx, 0), width - max(dx, 0))
    target[dst_y, dst_x] |= source[src_y, src_x]


def rays(mask, radius, dy, dx):
    """Find any obstacle at distances 1 through radius in one direction."""
    if radius < 1:
        raise ValueError("A ray must cover at least one pixel")
    result = np.zeros_like(mask)
    translated_or(result, mask, dy, dx)
    length = 1
    while length < radius:
        offset = min(length, radius - length)
        translated_or(result, result.copy(), dy * offset, dx * offset)
        length += offset
    return result


def brackets(blocker, radius):
    directions = np.zeros(blocker.shape, np.uint8)
    for dy, dx in ((0, 1), (1, 0), (1, 1), (1, -1)):
        directions += rays(blocker, radius, dy, dx) & rays(blocker, radius, -dy, -dx)
    return directions


def metrics(mask, truth, before, details=None):
    errors = quality(mask, truth)
    record = {**errors, "reduction": improvement(before, errors),
              "recovered_foreground": before["missing"] - errors["missing"],
              "additional_background": errors["false_added"] - before["false_added"]}
    if details is not None:
        record["detail"] = boundary_scores(mask, details)
    return record


def summarize(records, names):
    result = {}
    for name in names:
        pairs = [(row["before"], row["variants"][name]) for row in records]
        rates = [after["reduction"] for _, after in pairs if after["reduction"] is not None]
        start = sum(x["false_added"] + x["missing"] for x, _ in pairs)
        end = sum(x["false_added"] + x["missing"] for _, x in pairs)
        result[name] = {"median": median(rates), "pooled": (start - end) / start,
                        "regressions": sum(x < 0 for x in rates), "at_85": sum(x >= .85 for x in rates)}
    return result


def run(plan_path, output):
    plan = read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    cohorts = {"current": load_cases(read_json(Path(plan["confirmation"]))),
               "historical": read_json(Path(plan["historical"]))["records"]}
    process, start = psutil.Process(), monotonic()
    records = {}
    names = ("unconstrained", "near_one_axis", "far_one_axis", "far_two_axes", "thin_far_one_axis")
    for cohort, rows in cohorts.items():
        records[cohort] = []
        last = None
        for row in rows:
            if monotonic() - start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4 * 1024**3:
                raise RuntimeError("Study exceeded resource budget")
            if row["object_id"] != last:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            variants, condition = predict(rgb, guide, 1)
            before = quality(guide, truth)
            scores = dict.fromkeys(names, metrics(guide, truth, before))
            if condition["applied"]:
                details = reference_features(truth, guide)
                additions = variants["photometric_add"] & ~guide
                blockers = ~variants["photometric_add"]
                core = ~dilate(~blockers, plan["obstacle_open_radius"])
                thin = blockers & ~dilate(core, plan["obstacle_open_radius"])
                near = brackets(blockers, plan["near_radius"])
                far = brackets(blockers, plan["far_radius"])
                scores = {
                    "unconstrained": metrics(guide | additions, truth, before, details),
                    "near_one_axis": metrics(guide | (additions & (near >= 1)), truth, before, details),
                    "far_one_axis": metrics(guide | (additions & (far >= 1)), truth, before, details),
                    "far_two_axes": metrics(guide | (additions & (far >= 2)), truth, before, details),
                    "thin_far_one_axis": metrics(guide | (additions & (brackets(thin, plan["far_radius"]) >= 1)), truth, before, details),
                }
            records[cohort].append({"image": Path(row["image"]).name, "object_id": row["object_id"],
                                    "guide": row["guide"], "condition": condition,
                                    "truth_sha256": row["truth_sha256"],
                                    "gesture_sha256": row["gesture_mask_sha256"],
                                    "before": before, "variants": scores})
            print(f"{cohort} {len(records[cohort])}/{len(rows)}: {condition['applied']}", flush=True)
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": records,
                        "summary": {name: summarize(rows, names) for name, rows in records.items()},
                        "reserved_test_opened": False,
                        "seconds": monotonic() - start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
