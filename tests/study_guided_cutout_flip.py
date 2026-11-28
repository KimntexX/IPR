"""Train the guided cutout to predict edits directly on real gesture boundaries."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
from statistics import mean
from time import monotonic
import random

import numpy as np
import torch
from torch.nn import functional as F

from click_segmentation import sha256, write_json
from export_guided_cutout_user_guides import collect
from guided_cutout_cnn import GuidedCutout
from prepare_guided_cutout import read_json
from study_guided_cutout_adaptation import prepare_model
from study_guided_cutout_boundary import aggregate, score_gesture
from study_guided_cutout_cnn import native_patches, raster, read_object, tensor


class FlipCutout(GuidedCutout):
    def flip_logits(self, features, overview, indices):
        # Remove the segmentation skip: the head now scores "change the guide".
        guide_sign = features[:, 3:4] * 2 - 1
        return super().forward(features, overview, indices) - 2 * guide_sign

    def forward(self, features, overview=None, indices=None):
        guide_sign = features[:, 3:4] * 2 - 1
        flip = self.flip_logits(features, overview, indices) > 0
        return torch.where(flip, -guide_sign, guide_sign)


def train_step(model, optimizer, batch, device, width, positive_weight):
    features = torch.stack([tensor(p, device) for p in batch])
    labels = torch.from_numpy(np.stack([p[4] for p in batch])).to(device)[:, None]
    band = torch.from_numpy(np.stack([p[2] for p in batch])).to(device)[:, None].abs() <= width
    overview = torch.from_numpy(np.stack([p[5] for p in batch])).to(device).permute(0, 3, 1, 2).float() / 255
    indices = torch.from_numpy(np.stack([p[6] for p in batch])).to(device)
    known = band & (labels != 128)
    target = ((labels == 255) != (features[:, 3:4] > 0))
    if not known.any():
        raise ValueError("Batch needs known contour pixels")
    optimizer.zero_grad(set_to_none=True)
    logits = model.flip_logits(features, model.encode_context(overview), indices)
    loss = F.binary_cross_entropy_with_logits(
        logits[known], target[known].to(logits.dtype), pos_weight=logits.new_tensor(positive_weight))
    if not torch.isfinite(loss):
        raise ValueError("Non-finite loss")
    loss.backward()
    torch.nn.utils.clip_grad_norm_(optimizer.param_groups[0]["params"], 1, error_if_nonfinite=True)
    optimizer.step()
    return float(loss.detach())


def run(plan_path, checkpoint, result):
    plan = read_json(plan_path)
    if result.exists() or checkpoint.exists():
        raise FileExistsError("Trial output already exists")
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen input changed")
    setup = read_json(Path(plan["training_plan"]))
    training, missing = collect(setup, Path(setup["annotations"]), "train")
    boundary = read_json(Path(plan["boundary_result"]))
    frozen = {row["gesture_mask_sha256"] for row in boundary["training"]}
    if missing or len(training) != setup["expected_gestures"] or {row["gesture_mask_sha256"] for row in training} != frozen:
        raise ValueError("Training gestures changed")
    validation = read_json(Path(setup["validation_result"]))["records"]
    if len(validation) != setup["frozen_validation_gestures"]:
        raise ValueError("Frozen validation gestures missing")
    for field in ("capture_id", "source_sha256", "leakage_group"):
        if {row[field] for row in training} & {row[field] for row in validation}:
            raise ValueError(f"Partition overlap: {field}")

    width = boundary["selected_width_native_px"]
    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    device = torch.device("cuda")
    base = prepare_model(setup["checkpoint"], device)
    model = FlipCutout(use_context=True).to(device)
    model.load_state_dict(base.state_dict())
    del base
    model.requires_grad_(False)
    model.decoder[-1].requires_grad_(True)
    model.head.requires_grad_(True)
    model.train()
    optimizer = torch.optim.AdamW((p for p in model.parameters() if p.requires_grad), lr=plan["learning_rate"])
    started = monotonic()
    rng = random.Random(plan["seed"])
    samples = defaultdict(list)
    for row in training:
        rgb, labels = read_object([row])
        samples[row["capture_id"]].extend(native_patches(
            rgb, labels, raster(row), rng, count=plan["tiles_per_gesture"], use_context=True))
    del rgb, labels
    losses = []
    captures = sorted(samples)
    for step in range(plan["steps"]):
        if monotonic() - started > plan["training_budget_seconds"]:
            raise TimeoutError("Edit model training exceeded its budget")
        batch = [rng.choice(samples[k]) for k in rng.sample(captures, plan["batch"])]
        losses.append(train_step(model, optimizer, batch, device, width, plan["positive_weight"]))
        if (step + 1) % 128 == 0:
            print(f"{step + 1}/{plan['steps']} loss {mean(losses[-128:]):.5f}", flush=True)
    del samples, optimizer
    model.eval()
    with checkpoint.open("xb") as stream:
        torch.save({"edit_model": model.state_dict(), "step": plan["steps"], "overview_context": True}, stream)
    reference = {(row["object_id"], row["guide"]): row for row in
                 read_json(Path(plan["adaptation_result"]))["validation"]}
    results = []
    for row in validation:
        scored = score_gesture(row, model, device, [width], True)
        prior = reference[scored["object_id"], scored["guide"]]
        if scored["raw"] != prior["raw"] or scored["gesture_mask_sha256"] != prior["gesture_mask_sha256"]:
            raise ValueError("Frozen validation gesture changed")
        scored["previous_adaptation"] = prior["widths"][str(width)]
        results.append(scored)
    write_json(result, {
        "schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
        "plan_sha256": sha256(plan_path), "code_sha256": sha256(__file__),
        "checkpoint_sha256": sha256(checkpoint), "width_native_px": width, "losses": losses,
        "validation": results, "seconds": monotonic() - started, "test_opened": False,
        "summary": {kind: aggregate([r for r in results if r["guide"] == kind], width) for kind in ("trace", "paint")},
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "checkpoint", "result"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    run(args.plan, args.checkpoint, args.result)
