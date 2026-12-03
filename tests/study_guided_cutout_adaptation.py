"""Adapt the last decoder block to real gestures inside the frozen contour band."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
import random
from statistics import mean
from time import monotonic

import numpy as np
import torch

from click_segmentation import sha256, write_json
from compare_guided_cutout_checkpoints import load_model
from export_guided_cutout_user_guides import collect
from guided_cutout_cnn import masked_loss
from prepare_guided_cutout import read_json
from study_guided_cutout_boundary import aggregate, score_gesture
from study_guided_cutout_cnn import native_patches, raster, read_object, tensor


def prepare_model(checkpoint, device):
    model = load_model(checkpoint, device)
    model.requires_grad_(False)
    model.decoder[-1].requires_grad_(True)
    model.head.requires_grad_(True)
    # The existing skip produces the user's guide exactly when the learned edit is zero.
    torch.nn.init.zeros_(model.head.weight)
    torch.nn.init.zeros_(model.head.bias)
    return model.train()


def training_step(model, optimizer, patches, device, width, preservation):
    features = torch.stack([tensor(p, device) for p in patches])
    labels = torch.from_numpy(np.stack([p[4] for p in patches])).to(device)[:, None]
    distance = torch.from_numpy(np.stack([p[2] for p in patches])).to(device)[:, None]
    band = distance.abs() <= width
    if not ((labels != 128) & band).any():
        raise ValueError("Batch needs known contour pixels")
    overview = torch.from_numpy(np.stack([p[5] for p in patches])).to(device).permute(0, 3, 1, 2).float() / 255
    indices = torch.from_numpy(np.stack([p[6] for p in patches])).to(device)
    optimizer.zero_grad(set_to_none=True)
    logits = model(features, model.encode_context(overview), indices)
    loss = masked_loss(logits, labels, features[:, 3:4], band, preservation)
    if not torch.isfinite(loss):
        raise ValueError("Non-finite loss")
    loss.backward()
    torch.nn.utils.clip_grad_norm_(optimizer.param_groups[0]["params"], 1, error_if_nonfinite=True)
    optimizer.step()
    return float(loss.detach())


def run(plan_path, checkpoint_path, output):
    plan = read_json(plan_path)
    if checkpoint_path.exists() or output.exists():
        raise FileExistsError("Trial outputs already exist")
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen input changed")
    setup = read_json(Path(plan["training_plan"]))
    boundary = read_json(Path(plan["boundary_result"]))
    width = boundary["selected_width_native_px"]
    if width not in (1, 2, 4, 8, 16, 32):
        raise ValueError("Contour width must match a distance feature bin")
    training, missing = collect(setup, Path(setup["annotations"]), "train")
    frozen = {r["gesture_mask_sha256"] for r in boundary["training"]}
    if missing or len(training) != 16 or {r["gesture_mask_sha256"] for r in training} != frozen:
        raise ValueError("Training gestures differ from the boundary trial")
    validation = read_json(Path(setup["validation_result"]))["records"]
    for key in ("capture_id", "leakage_group", "source_sha256"):
        if {r[key] for r in training} & {r[key] for r in validation}:
            raise ValueError(f"Partition overlap: {key}")

    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    rng = random.Random(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    device = torch.device("cuda")
    model = prepare_model(setup["checkpoint"], device)
    optimizer = torch.optim.AdamW((p for p in model.parameters() if p.requires_grad), lr=plan["learning_rate"])
    samples = defaultdict(list)
    started = monotonic()
    for row in training:
        rgb, labels = read_object([row])
        samples[row["capture_id"]].extend(native_patches(
            rgb, labels, raster(row), rng, count=plan["tiles_per_gesture"], use_context=True))
    del rgb, labels
    losses = []
    captures = sorted(samples)
    for step in range(plan["steps"]):
        if monotonic() - started > plan["training_budget_seconds"]:
            raise TimeoutError("Adaptation exceeded the training budget")
        batch = [rng.choice(samples[key]) for key in rng.sample(captures, plan["batch"])]
        losses.append(training_step(model, optimizer, batch, device, width, tuple(plan["preservation_weights"])))
        if (step + 1) % 128 == 0:
            print(f"{step + 1}/{plan['steps']} loss {mean(losses[-128:]):.5f}", flush=True)
    del samples, optimizer
    model.eval()
    with checkpoint_path.open("xb") as stream:
        torch.save({"model": model.state_dict(), "step": plan["steps"], "overview_context": True}, stream)
    existing = {(r["object_id"], r["guide"]): r for r in boundary["validation"]}
    results = []
    for row in validation:
        adapted = score_gesture(row, model, device, [width], True)
        previous = existing[adapted["object_id"], adapted["guide"]]
        if adapted["raw"] != previous["raw"] or adapted["gesture_mask_sha256"] != previous["gesture_mask_sha256"]:
            raise ValueError("Frozen validation gesture changed")
        adapted["frozen_model_restricted"] = previous["widths"][str(width)]
        results.append(adapted)
    write_json(output, {
        "schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
        "plan_sha256": sha256(plan_path), "code_sha256": sha256(__file__),
        "checkpoint_sha256": sha256(checkpoint_path), "width_native_px": width,
        "losses": losses, "validation": results, "seconds": monotonic() - started,
        "summary": {kind: aggregate([r for r in results if r["guide"] == kind], width)
                    for kind in ("trace", "paint")},
        "test_opened": False,
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "checkpoint", "result"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    run(args.plan, args.checkpoint, args.result)
