"""Preserve the user mask where contrast-supported edits disagree across scales."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image, ImageFilter

from click_segmentation import sha256, write_json
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import raster, read_object
from study_guided_cutout_geodesic import corrections, summaries


def score(row, configs, full_metrics):
    rgb, labels = read_object([row])
    guide = raster(row)
    truth, known = labels == 255, labels != 128
    raw = measure(guide, truth, known)
    narrow, wide = [next(corrections(rgb, guide, [cfg]))[1:] for cfg in configs]
    smooth = np.asarray(Image.fromarray(rgb).filter(ImageFilter.GaussianBlur(1.5)))
    _, coarse, _ = next(corrections(smooth, guide, [configs[1]]))
    narrow_mask, _ = narrow
    wide_mask, band = wide
    agreement = {
        "wide-and-smoothed": wide_mask == coarse,
        "wide-and-narrow": wide_mask == narrow_mask,
        "all-three": (wide_mask == coarse) & (wide_mask == narrow_mask),
    }
    proposed = {"8px": narrow_mask, "12px": wide_mask,
                **{name: np.where(equal, wide_mask, guide) for name, equal in agreement.items()}}
    scores = {}
    for name, mask in proposed.items():
        changed = mask != guide
        if np.any(changed & ~band):
            raise ValueError("Unexpected edits outside the allowed band")
        metrics = measure(mask, truth, known) if full_metrics else {
            "iou": float(np.count_nonzero(mask & truth) / np.count_nonzero((mask | truth) & known))}
        scores[name] = {**metrics, "delta_iou": metrics["iou"] - raw["iou"],
                        "edited_pixels": int(np.count_nonzero(changed)),
                        "correct_flips": int(np.count_nonzero(changed & known & (mask == truth))),
                        "incorrect_flips": int(np.count_nonzero(changed & known & (mask != truth)))}
    return {"object_id": row["object_id"], "image": Path(row["image"]).name, "guide": row["guide"],
            "gesture_mask_sha256": row["gesture_mask_sha256"], "raw": raw, "scores": scores}


def run(plan_path, result):
    plan = read_json(plan_path)
    if result.exists():
        raise FileExistsError(result)
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen input changed")
    setup = read_json(Path(plan["training_plan"]))
    training, missing = collect(setup, Path(setup["annotations"]), "train")
    baseline = [read_json(Path(p)) for p in plan["baseline_results"]]
    for trial in baseline:
        if missing or {r["gesture_mask_sha256"] for r in training} != {
                r["gesture_mask_sha256"] for r in trial["training"]}:
            raise ValueError("Training gestures changed")
    configs = [trial["selected"] for trial in baseline]
    started = monotonic()
    rows = []
    for index, row in enumerate(training, 1):
        rows.append(score(row, configs, False))
        print(f"Training {index}/{len(training)}", flush=True)
    material = plan["material_iou_delta"]
    variants = [{"id": key} for key in rows[0]["scores"]]
    calibration = summaries(rows, variants, material)
    eligible = []
    for key in ("wide-and-smoothed", "wide-and-narrow", "all-three"):
        stats = calibration[key]
        if (stats["all"]["material_improvements"] >= 3
                and stats["all"]["material_regressions"] <= 2
                and all(stats[k]["median_paired_delta_iou"] >= 0 for k in ("trace", "paint"))):
            eligible.append(key)
    selected = max(eligible, key=lambda key: (
        calibration[key]["all"]["material_improvements"], -calibration[key]["all"]["material_regressions"],
        calibration[key]["all"]["median_paired_delta_iou"]), default=None)
    print(f"Selected on training: {selected}", flush=True)
    evaluated = []
    if selected is not None:
        validation = read_json(Path(setup["validation_result"]))["records"]
        if len(validation) != setup["frozen_validation_gestures"]:
            raise ValueError("Frozen validation gestures missing")
        for field in ("capture_id", "source_sha256", "leakage_group"):
            if {r[field] for r in training} & {r[field] for r in validation}:
                raise ValueError(f"Partition overlap: {field}")
        controls = [{(r["object_id"], r["guide"]): r for r in trial["validation"]} for trial in baseline]
        for index, row in enumerate(validation, 1):
            entry = score(row, configs, True)
            key = (entry["object_id"], entry["guide"])
            for label, control, cfg in zip(("8px", "12px"), controls, configs):
                if entry["raw"] != control[key]["raw"] or any(
                    entry["scores"][label][k] != control[key]["scores"][cfg["id"]][k]
                    for k in ("iou", "boundary_f_2px", "boundary_f_5px", "edited_pixels")
                ):
                    raise ValueError("Frozen comparator did not reproduce")
            entry["scores"] = {k: entry["scores"][k] for k in ("8px", "12px", selected)}
            evaluated.append(entry)
            print(f"Validation {index}/{len(validation)}", flush=True)
    write_json(result, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "selected": selected, "calibration": calibration,
                        "training": rows, "validation": evaluated, "test_opened": False,
                        "validation_summary": summaries(evaluated, [{"id": k} for k in ("8px", "12px", selected)],
                                                        material) if evaluated else {},
                        "seconds": monotonic() - started})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
