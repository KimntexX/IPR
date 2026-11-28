"""Which gesture prompt and which answer to ship with the beta model (B5)?

The editor's refinement sends the gesture to the segmentation model through
GesturePrompt. Two prompts exist (mask and anchors; weak mask) and SAM returns
four answers (single mask, then three alternatives). This study runs the
exported ONNX models (the beta model of Codex and the official SAM 2.1 tiny)
on the 32 development gestures of the bench (16 recent, 16 historical; the
reserve stays closed) and scores each prompt with each answer rule:
  single    the single mask (token 0)
  dynamic   the single mask unless unstable, then the best alternative (SAM2 without alternatives)
  first     the first alternative (token 1, what the bench keeps for the weak mask)
  best      the alternative with the highest predicted IoU
Score: share of the gesture errors (missing object + included background,
uncertain pixels excluded) removed, per gesture and pooled.

The bench of Codex (patch_detection) is imported read-only (--root); nothing
is written there. Usage (venv with onnxruntime, numpy, Pillow, torch):
  python -B study_gesture_prompt_choice.py --root PATCH_DETECTION --model NAME=FOLDER [...] --output result.json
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

RECENT_PLAN = "docs/validation/raw/b5-guided-cutout-confirmation-plan-v001-20261124T124510Z.json"
HISTORICAL_PLAN = "docs/validation/raw/b5-guided-historical-plan-v001-20261126T110824Z.json"
RULES = ("single", "dynamic", "first", "best")


def stability(logits, delta=0.05):
    inner, outer = (logits > delta).sum(), (logits > -delta).sum()
    return inner / outer if outer else 1.0


def choose(rule, masks, scores):
    if rule == "single":
        return 0
    best = 1 + int(np.argmax(scores[1:]))
    if rule == "dynamic":
        return 0 if stability(masks[0]) >= 0.98 else best
    return 1 if rule == "first" else best


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--model", action="append", required=True, help="NAME=FOLDER with encoder.onnx, decoder.onnx")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args(argv)
    args.output = args.output.resolve()
    models = {}
    for item in args.model:
        name, folder = item.split("=", 1)
        models[name] = Path(folder).resolve()
    if args.output.exists():
        raise FileExistsError(args.output)
    root = args.root.resolve()
    sys.path.insert(0, str(root / "tests"))
    os.chdir(root)  # relative paths of the bench; nothing written there
    import onnxruntime as ort
    import psutil
    import torch
    from PIL import Image
    from evaluate_guided_cutout_confirmation import load_cases
    from prepare_guided_cutout import read_json
    from study_guided_cutout_cnn import raster, read_object
    from study_guided_sam_mask import bounding_crop, prompts
    from study_guided_sam_multi_proposal import prompt_variants

    start = monotonic()
    def guard():
        if psutil.virtual_memory().percent >= 92:
            raise RuntimeError("RAM budget exceeded")

    options = ort.SessionOptions()
    options.intra_op_num_threads = 4
    sessions = {name: (ort.InferenceSession(str(f / "encoder.onnx"), options, providers=["CPUExecutionProvider"]),
                       ort.InferenceSession(str(f / "decoder.onnx"), options, providers=["CPUExecutionProvider"]))
                for name, f in models.items()}
    recent = load_cases(read_json(root / RECENT_PLAN))
    plan = read_json(root / HISTORICAL_PLAN)
    cases = [("recent", r) for r in recent] + [("historical", r) for r in read_json(root / plan["historical"])["records"]]
    mean = np.array([.485, .456, .406], np.float32)
    deviation = np.array([.229, .224, .225], np.float32)
    records, last = [], None
    for index, (cohort, row) in enumerate(cases):
        guard()
        if row["object_id"] != last:
            rgb, truth = read_object([row])
            last = row["object_id"]
        guide = raster(row)
        area = bounding_crop(guide)
        crop, gesture = rgb[area], guide[area]
        foreground, background = truth == 255, truth == 0
        def errors(mask):
            return int((mask & background).sum() + (~mask & foreground).sum())
        start_errors = errors(guide)
        view, coarse, box = prompts(crop, gesture)
        x = ((view.astype(np.float32) / 255 - mean) / deviation).transpose(2, 0, 1)[None].astype(np.float32)
        variants = {v: (m, p, l) for v, m, p, l, _ in prompt_variants(coarse, box)}
        for name, (encoder, decoder) in sessions.items():
            e0, e1, e2 = encoder.run(None, {"image": x})
            entry = {"cohort": cohort, "image": Path(row["image"]).name, "object_id": row["object_id"],
                     "guide": row["guide"], "model": name, "guide_errors": start_errors, "prompts": {}}
            for kind, variant in (("mask", "official"), ("weak", "weak_mask")):
                mask_input, points, labels = variants[variant]
                if kind == "weak" and not (labels == 1).any():
                    continue
                masks, scores, _ = decoder.run(None, {
                    "image_embed": e0, "high_res_0": e1, "high_res_1": e2,
                    "point_coords": points[None].astype(np.float32), "point_labels": labels[None].astype(np.float32),
                    "mask_input": mask_input[None].astype(np.float32), "has_mask_input": np.ones(1, np.float32)})
                per_token = []
                for k in range(4):
                    up = torch.nn.functional.interpolate(torch.from_numpy(masks[:, k:k + 1]), (1024, 1024),
                                                         mode="bilinear", align_corners=False)[0, 0].numpy()
                    local = np.asarray(Image.fromarray(up).crop(box).resize(gesture.shape[::-1],
                                                                            Image.Resampling.BILINEAR)) > 0
                    result = guide.copy()
                    result[area] = local
                    per_token.append(errors(result))
                    del result, local, up
                entry["prompts"][kind] = {
                    "token_errors": per_token, "scores": [float(s) for s in scores[0]],
                    "choices": {rule: choose(rule, masks[0], scores[0]) for rule in RULES}}
            records.append(entry)
        print(f"{index + 1}/{len(cases)} {Path(row['image']).name} {row['guide']}", flush=True)
        del crop, gesture

    summary = {}
    for name in sessions:
        for kind in ("mask", "weak"):
            for rule in RULES:
                rows = [r for r in records if r["model"] == name and kind in r["prompts"]]
                ends = [r["prompts"][kind]["token_errors"][r["prompts"][kind]["choices"][rule]] for r in rows]
                starts = [r["guide_errors"] for r in rows]
                reductions = [(s - e) / s for s, e in zip(starts, ends) if s]
                summary[f"{name}/{kind}/{rule}"] = {
                    "gestures": len(rows), "pooled_reduction": (sum(starts) - sum(ends)) / sum(starts),
                    "median_reduction": median(reductions), "regressions": sum(x < 0 for x in reductions),
                    "at_least_50_percent": sum(x >= .5 for x in reductions)}
    sources = {f: hashlib.sha256((root / "tests" / f).read_bytes()).hexdigest()
               for f in ("study_guided_sam_mask.py", "study_guided_sam_multi_proposal.py", "evaluate_guided_cutout_confirmation.py")}
    model_hashes = {name: {part: hashlib.sha256((f / f"{part}.onnx").read_bytes()).hexdigest() for part in ("encoder", "decoder")}
                    for name, f in models.items()}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps({
        "schema_version": 1, "created_utc": datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ"),
        "script_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(), "bench_sources_sha256": sources,
        "models_sha256": model_hashes, "plans": [RECENT_PLAN, HISTORICAL_PLAN], "rules": RULES,
        "runtime": f"onnxruntime {ort.__version__} CPU", "reserved_test_opened": False,
        "records": records, "summary": summary, "seconds": monotonic() - start}, indent=1), encoding="utf-8")
    for key, s in summary.items():
        print(f"{key:28s} cumul {100 * s['pooled_reduction']:6.1f} %  médiane {100 * s['median_reduction']:6.1f} %  "
              f"régressions {s['regressions']:2d}  >=50 % {s['at_least_50_percent']:2d}")


if __name__ == "__main__":
    main()
