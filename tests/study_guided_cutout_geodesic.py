"""Refine a narrow mask band with competing colour-aware paths from fixed labels."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np

from click_segmentation import sha256, write_json
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from study_guided_cutout_abstention import summarize
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import dilate, raster, read_object


def path_costs(rgb, guide, width):
    band = dilate(guide, width) & dilate(~guide, width)
    y, x = np.nonzero(band)
    if not x.size:
        raise ValueError("Guide needs a boundary")
    ids = np.full(guide.shape, -1, np.int32)
    ids[y, x] = np.arange(x.size, dtype=np.int32)
    source = rgb[y, x].astype(np.float32)
    distances = np.full((x.size, 2), np.inf, np.float32)
    edges = []
    for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
        yy, xx = y + dy, x + dx
        valid = (yy >= 0) & (yy < guide.shape[0]) & (xx >= 0) & (xx < guide.shape[1])
        indices = np.flatnonzero(valid)
        yy, xx = yy[valid], xx[valid]
        neighbour = ids[yy, xx]
        delta = source[indices] - rgb[yy, xx]
        cost = 1 + np.minimum(np.mean(delta * delta, axis=1) / 144, 20)
        anchor = neighbour < 0
        terminal_labels = guide[yy[anchor], xx[anchor]].astype(np.intp)
        terminal_indices = indices[anchor]
        distances[terminal_indices, terminal_labels] = np.minimum(
            distances[terminal_indices, terminal_labels], cost[anchor])
        edges.append((indices[~anchor], neighbour[~anchor], cost[~anchor, None]))
    for _ in range(3 * width):
        previous = distances
        distances = previous.copy()
        for ends, starts, costs in edges:
            distances[ends] = np.minimum(distances[ends], previous[starts] + costs)
        if np.array_equal(distances, previous):
            break
    return band, distances


def corrections(rgb, guide, configs):
    for width in sorted({c["width"] for c in configs}):
        band, distances = path_costs(rgb, guide, width)
        original = guide[band]
        bg, fg = distances.T
        both = np.isfinite(bg) & np.isfinite(fg)
        advantage = np.zeros(original.shape, np.float32)
        advantage[both] = (bg[both] - fg[both]) / (bg[both] + fg[both])
        for config in configs:
            if config["width"] != width:
                continue
            margin = config["margin"]
            result = guide.copy()
            result[band] = np.where(np.abs(advantage) > margin, advantage > 0, original)
            yield config["id"], result, band


def score(row, configs, full_metrics):
    rgb, labels = read_object([row])
    guide = raster(row)
    truth, known = labels == 255, labels != 128
    raw = measure(guide, truth, known)
    scores = {}
    for name, mask, band in corrections(rgb, guide, configs):
        edits = mask != guide
        if np.any(edits & ~band):
            raise ValueError("Edit escaped the allowed band")
        metrics = measure(mask, truth, known) if full_metrics else {
            "iou": float(np.count_nonzero(mask & truth) / np.count_nonzero((mask | truth) & known))}
        scores[name] = {**metrics, "delta_iou": metrics["iou"] - raw["iou"],
                        "edited_pixels": int(np.count_nonzero(edits)),
                        "correct_flips": int(np.count_nonzero(edits & known & (mask == truth))),
                        "incorrect_flips": int(np.count_nonzero(edits & known & (mask != truth)))}
    return {"object_id": row["object_id"], "image": Path(row["image"]).name, "guide": row["guide"],
            "gesture_mask_sha256": row["gesture_mask_sha256"], "truth_sha256": row["truth_sha256"],
            "raw": raw, "scores": scores}


def summaries(rows, configs, material):
    return {c["id"]: {kind: summarize([r for r in rows if kind == "all" or r["guide"] == kind],
                                     c["id"], material)
                      for kind in ("all", "trace", "paint")} for c in configs}


def run(plan_path, output):
    plan = read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen input changed")
    setup = read_json(Path(plan["training_plan"]))
    training, missing = collect(setup, Path(setup["annotations"]), "train")
    frozen_train = {r["gesture_mask_sha256"] for r in
                    read_json(Path(plan["boundary_result"]))["training"]}
    if missing or len(training) != 16 or {r["gesture_mask_sha256"] for r in training} != frozen_train:
        raise ValueError("Training gestures changed")
    started = monotonic()
    rows = []
    for index, row in enumerate(training, 1):
        rows.append(score(row, plan["configs"], False))
        print(f"Training {index}/{len(training)}", flush=True)
    material = plan["material_iou_delta"]
    calibration = summaries(rows, plan["configs"], material)
    eligible = [c for c in plan["configs"]
                if calibration[c["id"]]["all"]["material_improvements"] >= 3
                and calibration[c["id"]]["all"]["material_regressions"] <= 2
                and all(calibration[c["id"]][k]["median_paired_delta_iou"] >= 0 for k in ("trace", "paint"))]
    selected = max(eligible, key=lambda c: (calibration[c["id"]]["all"]["material_improvements"],
                   -calibration[c["id"]]["all"]["material_regressions"],
                   calibration[c["id"]]["all"]["median_paired_delta_iou"], -c["width"]), default=None)
    print(f"Selected: {selected}", flush=True)
    evaluated = []
    if selected is not None:
        validation = read_json(Path(setup["validation_result"]))["records"]
        for key in ("capture_id", "source_sha256", "leakage_group"):
            if {r[key] for r in training} & {r[key] for r in validation}:
                raise ValueError(f"Partition overlap: {key}")
        if len(validation) != setup["frozen_validation_gestures"]:
            raise ValueError("Frozen validation gestures missing")
        for index, row in enumerate(validation, 1):
            result = score(row, [selected], True)
            if result["raw"] != row["scores"]["guide"]:
                raise ValueError("Validation reference changed")
            evaluated.append(result)
            print(f"Validation {index}/{len(validation)}", flush=True)
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                       "plan_sha256": sha256(plan_path), "code_sha256": sha256(__file__),
                       "selected": selected, "calibration": calibration, "training": rows,
                       "validation": evaluated,
                       "validation_summary": summaries(evaluated, [selected], material) if evaluated else {},
                       "seconds": monotonic() - started, "test_opened": False})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
