"""Calibrate a direct edit model using gesture groups excluded from each fit."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
import random
from time import monotonic

import numpy as np
import torch

from click_segmentation import sha256, write_json
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from study_guided_cutout_abstention import summarize
from study_guided_cutout_adaptation import prepare_model
from study_guided_cutout_boundary import restrict
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import native_patches, predict, raster, read_object
from study_guided_cutout_flip import FlipCutout, train_step


class CalibratedFlipCutout(FlipCutout):
    threshold = 0.0

    def forward(self, features, overview=None, indices=None):
        sign = features[:, 3:4] * 2 - 1
        return torch.where(self.flip_logits(features, overview, indices) > self.threshold, -sign, sign)


def fit(samples, groups, setup, plan, device, width):
    torch.manual_seed(plan["seed"])
    rng = random.Random(plan["seed"])
    base = prepare_model(setup["checkpoint"], device)
    model = CalibratedFlipCutout(use_context=True).to(device)
    model.load_state_dict(base.state_dict())
    del base
    model.requires_grad_(False)
    model.decoder[-1].requires_grad_(True)
    model.head.requires_grad_(True)
    model.train()
    optimizer = torch.optim.AdamW((p for p in model.parameters() if p.requires_grad), lr=plan["learning_rate"])
    deadline = monotonic() + plan["training_budget_seconds"]
    losses = []
    for _ in range(plan["steps"]):
        if monotonic() > deadline:
            raise TimeoutError("Training budget exceeded")
        batch = [rng.choice(samples[k]) for k in rng.sample(groups, plan["batch"])]
        losses.append(train_step(model, optimizer, batch, device, width, plan["positive_weight"]))
    return model.eval(), losses


def score(row, model, device, width, thresholds, full_metrics):
    rgb, labels = read_object([row])
    guide = raster(row)
    truth, known = labels == 255, labels != 128
    raw = measure(guide, truth, known)
    scores = {}
    allowed_edits = None
    for threshold in thresholds:
        model.threshold = threshold
        deadline = monotonic() + 90

        def budget():
            if monotonic() > deadline:
                raise TimeoutError("Inference budget exceeded")

        prediction = predict(model, rgb, guide, device, budget)
        mask, band = restrict(guide, prediction, width)
        edits = mask != guide
        if np.any(edits & ~band) or (allowed_edits is not None and np.any(edits & ~allowed_edits)):
            raise ValueError("Boundary or monotonic threshold invariant failed")
        allowed_edits = edits
        metrics = measure(mask, truth, known) if full_metrics else {
            "iou": float(np.count_nonzero(mask & truth) / np.count_nonzero((mask | truth) & known))}
        scores[threshold] = {**metrics, "delta_iou": metrics["iou"] - raw["iou"],
                             "edited_pixels": int(np.count_nonzero(edits)),
                             "correct_flips": int(np.count_nonzero(edits & known & (mask == truth))),
                             "incorrect_flips": int(np.count_nonzero(edits & known & (mask != truth)))}
    return {"object_id": row["object_id"], "image": Path(row["image"]).name, "guide": row["guide"],
            "group": row["leakage_group"], "raw": raw, "scores": scores,
            "gesture_mask_sha256": row["gesture_mask_sha256"]}


def choose_threshold(calibration, plan):
    eligible = [t for t, s in calibration.items()
                if s["overall"]["material_improvements"] >= plan["min_material_improvements"]
                and s["overall"]["material_regressions"] <= plan["max_material_regressions"]
                and all(s[k]["median_paired_delta_iou"] >= 0 for k in ("trace", "paint"))]
    if not eligible:
        return None
    return max(eligible, key=lambda t: (calibration[t]["overall"]["material_improvements"],
                                        -calibration[t]["overall"]["material_regressions"],
                                        calibration[t]["overall"]["median_paired_delta_iou"], t))


def run(plan_path, checkpoint, result):
    plan = read_json(plan_path)
    if checkpoint.exists() or result.exists():
        raise FileExistsError("Trial output already exists")
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen input changed")
    setup = read_json(Path(plan["training_plan"]))
    training, missing = collect(setup, Path(setup["annotations"]), "train")
    boundary = read_json(Path(plan["boundary_result"]))
    if missing or len(training) != 16 or {row["gesture_mask_sha256"] for row in training} != {
            row["gesture_mask_sha256"] for row in boundary["training"]}:
        raise ValueError("Training gestures changed")
    width = boundary["selected_width_native_px"]
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    device = torch.device("cuda")
    started = monotonic()
    samples = defaultdict(list)
    rng = random.Random(plan["seed"])
    for row in training:
        rgb, labels = read_object([row])
        samples[row["leakage_group"]].extend(native_patches(
            rgb, labels, raster(row), rng, count=plan["tiles_per_gesture"], use_context=True))
    del rgb, labels
    groups = sorted(samples)
    if len(groups) != 8:
        raise ValueError("Expected eight independent training groups")
    random.Random(plan["seed"]).shuffle(groups)
    thresholds = plan["thresholds"]
    if thresholds != sorted(set(thresholds)):
        raise ValueError("Thresholds must be ordered and distinct")
    folded, folds = [], []
    for index in range(2):
        held = set(groups[index::2])
        fitted = [g for g in groups if g not in held]
        model, losses = fit(samples, fitted, setup, plan, device, width)
        folds.append({"fit_groups": fitted, "held_groups": sorted(held), "losses": losses})
        folded.extend(score(row, model, device, width, thresholds, False)
                      for row in training if row["leakage_group"] in held)
        print(f"Fold {index + 1}/2 complete", flush=True)
        del model
    if len(folded) != len(training):
        raise ValueError("Incomplete cross-validation scores")
    material = plan["material_iou_delta"]
    partitions = {"overall": folded, **{k: [r for r in folded if r["guide"] == k] for k in ("trace", "paint")}}
    calibration = {t: {k: summarize(rows, t, material) for k, rows in partitions.items()} for t in thresholds}
    selected = choose_threshold(calibration, plan)
    print(f"Calibrated threshold: {selected}", flush=True)

    validation_scores, final_losses = [], []
    if selected is not None:
        model, final_losses = fit(samples, groups, setup, plan, device, width)
        with checkpoint.open("xb") as stream:
            torch.save({"edit_model": model.state_dict(), "step": plan["steps"],
                        "overview_context": True, "threshold": selected}, stream)
        validation = read_json(Path(setup["validation_result"]))["records"]
        for field in ("capture_id", "source_sha256", "leakage_group"):
            if {row[field] for row in training} & {row[field] for row in validation}:
                raise ValueError(f"Partition overlap: {field}")
        for row in validation:
            scored = score(row, model, device, width, [selected], True)
            if scored["raw"] != row["scores"]["guide"]:
                raise ValueError("Validation reference changed")
            validation_scores.append(scored)
    summary = ({kind: summarize([r for r in validation_scores if r["guide"] == kind], selected, material)
                for kind in ("trace", "paint")} if validation_scores else {})
    write_json(result, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "code_sha256": sha256(__file__),
                        "folds": folds, "calibration": calibration, "selected_threshold": selected,
                        "training_held_out": folded, "final_losses": final_losses,
                        "checkpoint_sha256": sha256(checkpoint) if checkpoint.exists() else None,
                        "validation": validation_scores, "validation_summary": summary,
                        "seconds": monotonic() - started, "test_opened": False})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "checkpoint", "result"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    run(args.plan, args.checkpoint, args.result)
