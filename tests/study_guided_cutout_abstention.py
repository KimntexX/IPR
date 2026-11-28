"""Evaluate logit-gated edits on frozen manual gestures."""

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
from study_guided_cutout_boundary import restrict
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import predict, raster, read_object


class MarginGate(torch.nn.Module):
    def __init__(self, model, threshold):
        super().__init__()
        self.model = model
        self.threshold = threshold
        self.use_context = model.use_context

    def encode_context(self, overview):
        return self.model.encode_context(overview)

    def forward(self, features, overview=None, indices=None):
        logits = self.model(features, overview, indices)
        guide_sign = features[:, 3:4] * 2 - 1
        # Only an opposite sign with sufficient magnitude can flip the guide.
        return torch.where(logits.abs() >= self.threshold, logits, guide_sign)


def score(row, model, device, width, thresholds, full_metrics):
    rgb, labels = read_object([row])
    guide = raster(row)
    truth, known = labels == 255, labels != 128
    baseline = measure(guide, truth, known)
    scores = {}
    allowable_edits = None
    for threshold in thresholds:
        started = monotonic()

        def budget():
            if monotonic() - started > 90:
                raise TimeoutError(f"Inference exceeded budget: {row['object_id']}")

        proposed = predict(MarginGate(model, threshold), rgb, guide, device, budget)
        mask, band = restrict(guide, proposed, width)
        edits = mask != guide
        if np.any(edits & ~band):
            raise ValueError("Unexpected edit outside the band")
        if allowable_edits is not None and np.any(edits & ~allowable_edits):
            raise ValueError("Threshold introduced an edit")
        allowable_edits = edits
        metrics = measure(mask, truth, known) if full_metrics else {
            "iou": float(np.count_nonzero(mask & truth) / np.count_nonzero((mask | truth) & known))
        }
        scores[threshold] = {**metrics, "delta_iou": metrics["iou"] - baseline["iou"],
                             "edited_pixels": int(np.count_nonzero(edits)),
                             "correct_flips": int(np.count_nonzero(edits & known & (mask == truth))),
                             "incorrect_flips": int(np.count_nonzero(edits & known & (mask != truth)))}
    return {"image": Path(row["image"]).name, "object_id": row["object_id"], "guide": row["guide"],
            "gesture_mask_sha256": row["gesture_mask_sha256"], "raw": baseline, "scores": scores}


def summarize(rows, threshold, material):
    values = [r["scores"][threshold] for r in rows]
    deltas = [v["delta_iou"] for v in values]
    result = {
        "gestures": len(rows), "median_paired_delta_iou": median(deltas),
        "improvements": sum(d > 0 for d in deltas), "regressions": sum(d < 0 for d in deltas),
        "material_improvements": sum(d >= material for d in deltas),
        "material_regressions": sum(d <= -material for d in deltas),
        "edited_pixels": sum(v["edited_pixels"] for v in values),
        "correct_flips": sum(v["correct_flips"] for v in values),
        "incorrect_flips": sum(v["incorrect_flips"] for v in values),
    }
    if "boundary_f_2px" in values[0]:
        for metric in ("iou", "boundary_f_2px", "boundary_f_5px"):
            result[f"median_{metric}"] = median(v[metric] for v in values)
    return result


def choose_threshold(calibration, minimum_improvements):
    baseline = calibration[0.0]
    viable = [(t, s) for t, s in calibration.items() if t > 0
              and s["material_improvements"] >= minimum_improvements
              and s["material_regressions"] < baseline["material_regressions"]]
    if not viable:
        return None
    return min(viable, key=lambda item: (item[1]["material_regressions"],
                                       -item[1]["material_improvements"],
                                       -item[1]["median_paired_delta_iou"], item[0]))[0]


def run(plan_path, output):
    plan = read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen input changed")
    setup = read_json(Path(plan["training_plan"]))
    training, missing = collect(setup, Path(setup["annotations"]), "train")
    boundary = read_json(Path(plan["boundary_result"]))
    if missing or {r["gesture_mask_sha256"] for r in training} != {
            r["gesture_mask_sha256"] for r in boundary["training"]}:
        raise ValueError("Training gestures changed")
    thresholds = tuple(plan["logit_thresholds"])
    if thresholds[0] != 0 or tuple(sorted(set(thresholds))) != thresholds:
        raise ValueError("Expected increasing thresholds starting at zero")
    width, material = plan["width_native_px"], plan["material_iou_delta"]
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    device = torch.device("cuda")
    model = load_model(plan["checkpoint"], device)
    train_scores = [score(r, model, device, width, thresholds, False) for r in training]
    calibration = {t: summarize(train_scores, t, material) for t in thresholds}
    selected = choose_threshold(calibration, plan["min_material_training_improvements"])
    print(f"Threshold selected on training gestures: {selected}", flush=True)

    validation = read_json(Path(plan["validation_gestures"]))["records"]
    for key in ("capture_id", "source_sha256", "leakage_group"):
        if {r[key] for r in validation} & {r[key] for r in training}:
            raise ValueError(f"Partition overlap: {key}")
    prior = {(r["object_id"], r["guide"]): r for r in read_json(Path(plan["adaptation_result"]))["validation"]}
    if len(validation) != len(prior) or len(validation) != setup["frozen_validation_gestures"]:
        raise ValueError("Incomplete comparison gestures")
    applied = [0.0] if selected is None else [0.0, selected]
    results = []
    for row in validation:
        scored = score(row, model, device, width, applied, True)
        old = prior[scored["object_id"], scored["guide"]]
        if old["gesture_mask_sha256"] != scored["gesture_mask_sha256"] or old["raw"] != scored["raw"]:
            raise ValueError("Validation reference changed")
        if abs(old["widths"][str(width)]["iou"] - scored["scores"][0.0]["iou"]) > 1e-5:
            raise ValueError("Ungated model did not reproduce the previous score")
        results.append(scored)
    summary = {kind: {t: summarize([r for r in results if r["guide"] == kind], t, material) for t in applied}
               for kind in ("trace", "paint")}
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "code_sha256": sha256(__file__),
                        "selected_logit_threshold": selected, "calibration": calibration,
                        "training": train_scores, "validation": results, "validation_summary": summary,
                        "checkpoint_updated": False, "test_opened": False})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
