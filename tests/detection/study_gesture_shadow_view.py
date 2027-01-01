"""Shadow-lifted views for gesture-guided SAM (B5 point 3): does a tonal lift help beyond one scene?

Codex found on the arm of 6V1A9539 that SAM reads a shadow-lifted view better
(log1p(k Y) / (Y log1p(k)) on linear RGB, k = 8 or 64 chosen by hand, local
window). This study asks whether a lift of the whole area shown to SAM, with k
fixed or chosen automatically from the area, helps on the 32 development
gestures of the bench (16 recent, 16 historical), and where it hurts.

The RAW files of these scenes are not on this computer: the lift is applied to
the decoded JPEG (linear after the sRGB curve). It measures the tonal effect,
not the extra shadow precision of the RAW.

The bench of Codex (patch_detection) is imported read-only from --bench with
--root as working folder; nothing is written there. The reserved qualification
set is never opened. Usage (venv with CUDA torch and sam2):
  python -B study_gesture_shadow_view.py --root PATCH_DETECTION --output result.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np

BENCH_FILES = ("evaluate_guided_cutout_confirmation.py", "study_guided_cutout_cnn.py", "study_guided_sam_mask.py",
               "study_guided_sam_multi_proposal.py", "guided_completion_photometry.py")
RECENT_PLAN = "docs/validation/raw/b5-guided-cutout-confirmation-plan-v001-20261124T124510Z.json"
HISTORICAL_PLAN = "docs/validation/raw/b5-guided-historical-plan-v001-20261126T110824Z.json"
VIEWS = {  # name: (fixed k, (quantile, target)) ; automatic k when the second item is set
    "neutral": (0.0, None),
    "k8": (8.0, None),
    "k64": (64.0, None),
    "auto_q25_t010": (None, (25, 0.10)),
    "auto_q10_t005": (None, (10, 0.05)),
}


def lifted(linear, k):
    """Codex's lift: log1p(k Y) / (Y log1p(k)) on the three channels, RGB ratios kept."""
    if k <= 0:
        return linear
    from guided_completion_photometry import LUMA
    luma = np.maximum(linear @ LUMA, 1e-7)
    gain = np.log1p(k * luma) / (luma * np.log1p(k))
    return linear * gain[:, :, None].astype(np.float32)


def lifted_view(crop, k, rows=256):
    """8-bit lifted view, computed by bands of rows to keep the memory low."""
    if k <= 0:
        return crop
    from guided_completion_photometry import decode_srgb, encode_view
    out = np.empty_like(crop)
    for top in range(0, crop.shape[0], rows):
        out[top:top + rows] = encode_view(lifted(decode_srgb(crop[top:top + rows]), k), "neutral")
    return out


def area_luma_quantile(crop, quantile, step=4):
    """Quantile of the linear luma of the area, on a regular subsample."""
    from guided_completion_photometry import LUMA, decode_srgb
    return float(np.percentile(np.maximum(decode_srgb(crop[::step, ::step]) @ LUMA, 0), quantile))


def automatic_k(y, target):
    """Smallest k bringing the area luma quantile y up to the target; 0 when it is already there."""
    if y >= target:
        return 0.0
    y = max(y, 1e-6)
    low, high = 0.0, 4096.0
    f = lambda k: np.log1p(k * y) / np.log1p(k) if k > 0 else y  # increasing in k for y < 1
    if f(high) < target:
        return high
    for _ in range(60):
        mid = (low + high) / 2
        low, high = (mid, high) if f(mid) < target else (low, mid)
    return high


def answer(predictor, rgb, guide, kind):
    """Area prompt of the bench (official or weak mask) and its post-processing, as GesturePrompt does."""
    from PIL import Image
    from study_guided_sam_mask import prompts
    from study_guided_sam_multi_proposal import prompt_variants
    image, coarse, box = prompts(rgb, guide)
    variants = {name: (mask, points, labels, multi) for name, mask, points, labels, multi in prompt_variants(coarse, box)}
    mask, points, labels, multi = variants["official" if kind == "mask" else "weak_mask"]
    if kind == "weak" and not (labels == 1).any():
        return None
    predictor.set_image(image)
    try:
        logits, scores, _ = predictor.predict(mask_input=mask, point_coords=points if len(labels) else None,
                                              point_labels=labels if len(labels) else None,
                                              multimask_output=multi, return_logits=True)
        if not np.isfinite(logits).all():
            raise ValueError("Nonfinite SAM logits")
        resized = Image.fromarray(logits[0]).crop(box).resize(guide.shape[::-1], Image.Resampling.BILINEAR)
        return np.asarray(resized) > 0
    finally:
        predictor.reset_predictor()


def errors(mask, truth):
    foreground, background = truth == 255, truth == 0
    return int((mask & background).sum()), int((~mask & foreground).sum())


def gestures(root):
    """The 16 recent and 16 historical development gestures, with the loaders of the bench."""
    from evaluate_guided_cutout_confirmation import load_cases
    from prepare_guided_cutout import read_json
    recent = load_cases(read_json(root / RECENT_PLAN))
    plan = read_json(root / HISTORICAL_PLAN)
    historical = read_json(root / plan["historical"])["records"]
    return [("recent", r) for r in recent] + [("historical", r) for r in historical]


def summarise(records, model, kind, view):
    rows = [r for r in records if r["model"] == model and r["kind"] == kind and view in r["views"]]
    base = [r for r in rows if "neutral" in r["views"]]
    start = sum(r["guide_errors"] for r in rows)
    end = sum(sum(r["views"][view]["errors"]) for r in rows)
    reductions = [r["views"][view]["reduction"] for r in rows]
    better = sum(r["views"][view]["reduction"] > r["views"]["neutral"]["reduction"] + 1e-9 for r in base)
    worse = sum(r["views"][view]["reduction"] < r["views"]["neutral"]["reduction"] - 1e-9 for r in base)
    return {"gestures": len(rows), "pooled_reduction": (start - end) / start if start else None,
            "median_reduction": median(reductions) if reductions else None,
            "better_than_neutral": better, "worse_than_neutral": worse,
            "regressions_vs_gesture": sum(x < 0 for x in reductions)}


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True, help="patch_detection worktree (read-only)")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--max-seconds", type=float, default=3600)
    args = parser.parse_args(argv)
    args.output = args.output.resolve()  # before moving into the bench folder
    if args.output.exists():
        raise FileExistsError(args.output)
    root = args.root.resolve()
    bench = root / "tests"
    sys.path.insert(0, str(bench))
    os.chdir(root)  # the bench reads relative paths; nothing is written there
    import psutil
    import torch
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor
    from study_guided_cutout_cnn import raster, read_object
    from study_guided_sam_mask import bounding_crop

    start, process = monotonic(), psutil.Process()

    def guard():
        if monotonic() - start > args.max_seconds or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Study exceeded its time or RAM budget")
        if process.memory_info().rss > 6 * 1024**3 or torch.cuda.max_memory_allocated() > 6 * 1024**3:
            raise MemoryError("Study exceeded its process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    weights = {"tiny": ("t", root / "build-patch_detection/models/sam2.1_hiera_tiny.pt"),
               "large": ("l", root / "build-patch_detection/models/sam2.1_hiera_large.pt")}
    predictors = {name: SAM2ImagePredictor(build_sam2(f"configs/sam2.1/sam2.1_hiera_{letter}.yaml", str(file),
                                                      device="cuda", apply_postprocessing=False).eval(),
                                           max_hole_area=0, max_sprinkle_area=0)
                  for name, (letter, file) in weights.items()}
    cases = gestures(root)
    records, last = [], None
    with torch.inference_mode():
        for index, (cohort, row) in enumerate(cases):
            guard()
            if row["object_id"] != last:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            area = bounding_crop(guide)
            crop, gesture = np.ascontiguousarray(rgb[area]), guide[area]
            ks = {name: (fixed if fixed is not None else automatic_k(area_luma_quantile(crop, rule[0]), rule[1]))
                  for name, (fixed, rule) in VIEWS.items()}
            start_errors = sum(errors(guide, truth))
            entries = {(model, kind): {"cohort": cohort, "image": Path(row["image"]).name, "object_id": row["object_id"],
                                       "guide": row["guide"], "model": model, "kind": kind,
                                       "guide_errors": start_errors, "views": {}}
                       for model in predictors for kind in ("mask", "weak")}
            for name, k in ks.items():  # one view in memory at a time
                guard()
                view = lifted_view(crop, k)
                for (model, kind), entry in entries.items():
                    guard()
                    local = answer(predictors[model], view, gesture, kind)
                    if local is None:
                        continue
                    result = guide.copy()
                    result[area] = local
                    added, missing = errors(result, truth)
                    entry["views"][name] = {"k": k, "errors": [added, missing],
                                            "reduction": (start_errors - added - missing) / start_errors
                                            if start_errors else None}
                    del result, local
                del view
            records.extend(entries.values())
            del crop
            print(f"{index + 1}/{len(cases)} {Path(row['image']).name} {row['guide']} k="
                  + ", ".join(f"{n}:{k:.3g}" for n, k in ks.items()), flush=True)
    summary = {model: {kind: {view: summarise(records, model, kind, view) for view in VIEWS}
                       for kind in ("mask", "weak")} for model in weights}
    sources = {name: hashlib.sha256((bench / name).read_bytes()).hexdigest() for name in BENCH_FILES}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps({
        "schema_version": 1, "created_utc": datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ"),
        "script_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        "bench_sources_sha256": sources, "plans": [RECENT_PLAN, HISTORICAL_PLAN],
        "lift": "log1p(k Y) / (Y log1p(k)) on linear RGB decoded from the JPEG, whole SAM area, then sRGB",
        "views": {n: {"k": f, "rule": r} for n, (f, r) in VIEWS.items()},
        "raw_available": False, "reserved_test_opened": False,
        "records": records, "summary": summary, "seconds": monotonic() - start}, indent=1), encoding="utf-8")
    print(json.dumps(summary, indent=1))


if __name__ == "__main__":
    main()
