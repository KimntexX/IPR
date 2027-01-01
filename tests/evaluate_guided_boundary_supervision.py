"""Compare paired CNNs with the stored IPR baseline on reviewed guide gestures."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from guided_cutout_cnn import GuidedCutout
from prepare_guided_cutout import read_json
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import predict, raster, read_object


def load_models(plan, device):
    models = {}
    for name, variant in plan["arms"].items():
        training_path = Path(variant)
        training = read_json(training_path)
        for path, digest in training["hashes"].items():
            if sha256(path) != digest:
                raise ValueError(f"Training input changed: {path}")
        proof = read_json(Path(training["result"]))
        checkpoint = Path(training["assets"]) / f"step-{training['steps']}.pt"
        if proof["plan_sha256"] != sha256(training_path) or proof["checkpoint_sha256"] != sha256(checkpoint):
            raise ValueError(f"Unverified checkpoint: {checkpoint}")
        state = torch.load(checkpoint, map_location="cpu", weights_only=True)
        if state["band_radius"] != training["band_radius"] or state["boundary_weight"] != training["boundary_weight"]:
            raise ValueError(f"Checkpoint configuration differs: {checkpoint}")
        model = GuidedCutout(use_context=training["overview_context"],
                             supervise_boundary=bool(training["boundary_weight"]))
        model.load_state_dict(state["model"])
        models[name] = model.to(device).eval(), state["band_radius"]
    return models


def paired_summary(records, metrics, material):
    summary = {}
    for guide in ("trace", "paint"):
        rows = [row for row in records if row["guide"] == guide]
        comparisons = {}
        for comparator in ("raw", "ipr", "mask"):
            deltas = {metric: [row["mask-and-boundary"][metric] - row[comparator][metric] for row in rows]
                      for metric in metrics}
            comparisons[comparator] = {
                "median_delta": {metric: median(values) for metric, values in deltas.items()},
                "material_iou_wins": sum(delta >= material for delta in deltas["iou"]),
                "material_iou_losses": sum(delta <= -material for delta in deltas["iou"]),
            }
        summary[guide] = comparisons
    return summary


def run(path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(path)
    for filename, digest in plan["inputs"].items():
        if sha256(filename) != digest:
            raise ValueError(f"Confirmation input changed: {filename}")
    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cuda.matmul.allow_tf32 = False
    process = psutil.Process()
    started = monotonic()

    def budget():
        if psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4 * 1024**3:
            raise MemoryError("Confirmation memory budget reached")
        if torch.cuda.memory_allocated() > 4 * 1024**3:
            raise MemoryError("Confirmation CUDA budget reached")
        if monotonic() - started > plan["max_seconds"]:
            raise TimeoutError("Confirmation time limit reached")

    confirmation = read_json(Path(plan["confirmation"]))
    cases = load_cases(confirmation)
    baseline = read_json(Path(plan["ipr_result"]))
    if baseline["plan_sha256"] != sha256(plan["confirmation"]):
        raise ValueError("IPR baseline refers to a different confirmation plan")
    by_gesture = {(r["object_id"], r["guide"]): r for r in baseline["records"]}
    training = read_json(Path(plan["arms"]["mask"]))
    held = set(training["excluded_leakage_groups"])
    development = [r for r in read_json(Path(training["guides"]))["records"]
                   if r["split"] == "train" and r["leakage_group"] not in held]
    for field in ("capture_id", "source_sha256", "leakage_group"):
        if {r[field] for r in cases} & {r[field] for r in development}:
            raise ValueError(f"Training/confirmation overlap: {field}")

    models = load_models(plan, device)
    records = []
    for row in cases:
        budget()
        witness = by_gesture[row["object_id"], row["guide"]]
        if any(witness[field] != row[field] for field in ("truth_sha256", "gesture_mask_sha256")):
            raise ValueError("Confirmation gesture or reference changed")
        rgb, labels = read_object([row])
        guide = raster(row)
        known, truth = labels != 128, labels == 255
        raw = measure(guide, truth, known)
        if raw != witness["raw"]:
            raise ValueError("Stored IPR baseline used a different guide")
        result = {key: witness[key] for key in ("object_id", "image", "guide", "truth_sha256",
                                                "gesture_mask_sha256")}
        result.update(raw=raw, ipr=witness["scores"][baseline["candidate"]])
        for name, (model, radius) in models.items():
            start = monotonic()
            prediction = predict(model, rgb, guide, device, budget, band_radius=radius)
            seconds = monotonic() - start
            result[name] = {**measure(prediction, truth, known), "seconds": seconds}
            del prediction
        records.append(result)
        print(f"{len(records)}/{len(cases)} {result['image']} {result['guide']}", flush=True)

    summary = paired_summary(records, plan["metrics"], plan["material_iou_delta"])
    median_gains = all(group[comparator]["median_delta"][metric] > 0
                       for group in summary.values() for comparator in ("ipr", "mask")
                       for metric in ("boundary_f_2px", "boundary_f_5px"))
    ipr_losses = sum(group["ipr"]["material_iou_losses"] for group in summary.values())
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(path), "records": records, "summary": summary,
                        "ipr_baseline": baseline["candidate"],
                        "boundary_medians_all_positive": median_gains, "material_ipr_losses": ipr_losses,
                        "numerical_gate_passed": median_gains and ipr_losses <= 2,
                        "seconds": monotonic() - started, "photo_9539_scored": False})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    run(args.plan, args.output)
