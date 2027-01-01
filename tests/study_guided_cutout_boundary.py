"""Test boundary-only edits with the frozen 70-mask checkpoint and real gestures."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import torch

from click_segmentation import sha256, write_json
from compare_guided_cutout_checkpoints import load_model
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import dilate, predict, raster, read_object


WIDTHS = (4, 8, 16, 32, 64)


def restrict(guide, prediction, width):
    band = dilate(guide, width) & dilate(~guide, width)
    return np.where(band, prediction, guide), band


def score_gesture(row, model, device, widths, score_edges):
    rgb, labels = read_object([row])
    guide = raster(row)
    truth, known = labels == 255, labels != 128
    started = monotonic()

    def budget():
        if monotonic() - started > 90:
            raise TimeoutError(f"Inference exceeded budget: {row['object_id']}")

    prediction = predict(model, rgb, guide, device, budget)
    original = measure(guide, truth, known)
    scores = {}
    for width in widths:
        candidate, band = restrict(guide, prediction, width)
        changed = candidate != guide
        outside = int(np.count_nonzero(changed & ~band))
        if outside:
            raise AssertionError("Selection outside the boundary band was modified")
        score = (measure(candidate, truth, known) if score_edges else
                 {"iou": float(np.count_nonzero(candidate & truth) / np.count_nonzero((candidate | truth) & known))})
        scores[width] = {**score, "delta_iou": score["iou"] - original["iou"], "outside_edits": outside,
                         "changed_px": int(np.count_nonzero(changed))}
    return {"image": Path(row["image"]).name, "object_id": row["object_id"], "guide": row["guide"],
            "gesture_revision": row["gesture_revision"], "gesture_mask_sha256": row["gesture_mask_sha256"],
            "truth_sha256": row["truth_sha256"], "raw": original,
            "unrestricted": measure(prediction, truth, known), "widths": scores}


def aggregate(rows, width):
    deltas = [row["widths"][width]["delta_iou"] for row in rows]
    return {"median_paired_delta_iou": median(deltas), "improved": sum(d > 0 for d in deltas),
            "worsened": sum(d < 0 for d in deltas), "unchanged": sum(d == 0 for d in deltas)}


def run(plan_path, output):
    plan = read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    inputs = {**plan["partition_inputs"], **plan["boundary_inputs"]}
    if any(sha256(path) != digest for path, digest in inputs.items()):
        raise ValueError("Frozen input changed")
    training, missing = collect(plan, Path(plan["annotations"]), "train")
    if missing or len(training) != plan["expected_gestures"]:
        raise ValueError("Incomplete training gestures")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    device = torch.device("cuda")
    model = load_model(plan["checkpoint"], device)
    training_scores = [score_gesture(row, model, device, WIDTHS, False) for row in training]
    trials = {width: aggregate(training_scores, width) for width in WIDTHS}
    selected = max(WIDTHS, key=lambda width: (trials[width]["median_paired_delta_iou"],
                                             -trials[width]["worsened"], -width))
    print(f"Training selection: {selected} native pixels", flush=True)

    validation = read_json(Path(plan["validation_result"]))["records"]
    if len(validation) != plan["frozen_validation_gestures"]:
        raise ValueError("Frozen validation gestures missing")
    for field in ("capture_id", "leakage_group", "source_sha256"):
        if {r[field] for r in training} & {r[field] for r in validation}:
            raise ValueError(f"Partition overlap: {field}")
    results = []
    for row in validation:
        scored = score_gesture(row, model, device, [selected], True)
        if scored["raw"] != row["scores"]["guide"]:
            raise ValueError("Raw guide score differs from previous validation")
        results.append(scored)
    write_json(output, {
        "schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
        "study_code_sha256": sha256(__file__), "plan_sha256": sha256(plan_path),
        "selected_width_native_px": selected, "training_candidate_widths": trials,
        "training": training_scores, "validation": results,
        "validation_summary": {kind: aggregate([r for r in results if r["guide"] == kind], selected)
                               for kind in ("trace", "paint")},
        "test_opened": False, "checkpoint_updated": False,
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    run(args.plan, args.output)
