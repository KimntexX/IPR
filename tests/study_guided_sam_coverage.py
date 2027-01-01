"""Synthesize complementary whole-object and native masks and test their coverage."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_prompts import infer
from study_guided_sam_tiles import fuse, predict


def mask_candidates(rgb, guide, predictor, budget, plan, base, adapted):
    whole = infer(predictor, rgb, guide)
    start = whole["global"]
    refined, _ = fuse(rgb, start, predictor, budget)
    # Include a closer crop as complementary context. Restore untouched pixel geometry.
    left, top, right, bottom = Image.fromarray(guide).getbbox()
    height, width = guide.shape
    margin = max(48, round(.07*max(right-left, bottom-top)))
    tight = np.s_[max(0,top-margin):min(height,bottom+margin),
                  max(0,left-margin):min(width,right+margin)]
    hint = start.copy()
    inner = predict(predictor, rgb[tight], guide[tight])
    if inner is not None:
        hint[tight] = inner
    predictor.model.sam_mask_decoder.load_state_dict(adapted)
    extra = predict(predictor, rgb, guide)
    predictor.model.sam_mask_decoder.load_state_dict(base)
    if extra is None:
        raise ValueError("Missing adapted proposal")
    primary = refined["tiles_majority"]
    broad = (hint.astype(np.uint8) + extra + whole["lifted_shadows"]) >= 2
    new_masks = {**whole, **refined, "tight": hint, "adapted": extra}
    # Retain the primary where the auxiliary proposals disagree with each other.
    unanimous_fg = hint & extra & whole["lifted_shadows"]
    unanimous_bg = ~(hint | extra | whole["lifted_shadows"])
    uncertain = dilate(primary, 64) & dilate(~primary, 64)
    fused = np.where(uncertain & (unanimous_fg | unanimous_bg), unanimous_fg, primary)
    # Large deletions deep in a predominantly preserved gesture are risky.
    keep = guide & ~dilate(~guide, 40)
    deleted = np.count_nonzero(keep & ~fused) / max(1, np.count_nonzero(keep))
    if deleted > plan["inner_loss_limit"]:
        guarded = fused | keep
    else:
        guarded = fused
    return {**new_masks, "auxiliary_majority": broad, "native_agreement": fused,
            "native_agreement_protected": guarded}


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    start, process = monotonic(), psutil.Process()

    def budget():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Coverage trial exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Coverage trial exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    base = {name: value.detach().cpu().clone() for name, value in model.sam_mask_decoder.state_dict().items()}
    adapted = torch.load(plan["decoder"], weights_only=True, map_location="cpu")
    rows = load_cases(read_json(Path(plan["confirmation"])))
    old = read_json(Path(plan["tiles_baseline"]))["records"]
    witnesses = {(r["object_id"], r["guide"]): r["variants"]["tiles_majority"] for r in old}
    records = []
    with torch.inference_mode():
        for row in rows:
            budget()
            rgb, truth = read_object([row])
            guide = raster(row)
            area = bounding_crop(guide)
            candidates = mask_candidates(rgb[area], guide[area], predictor, budget, plan, base, adapted)
            initial = quality(guide, truth)
            variants = {}
            any_foreground, any_background = guide.copy(), ~guide
            for name, mask in candidates.items():
                full = guide.copy()
                full[area] = mask
                variants[name] = quality(full, truth)
                any_foreground[area] |= mask
                any_background[area] |= ~mask
            expected = witnesses[row["object_id"], row["guide"]]
            if any(value != expected[key] for key, value in variants["tiles_majority"].items()):
                raise ValueError("Frozen tile results changed")
            variants["pixel_oracle"] = {
                "false_added": int(np.count_nonzero((truth == 0) & ~any_background)),
                "missing": int(np.count_nonzero((truth == 255) & ~any_foreground)),
            }
            for scores in variants.values():
                scores["reduction"] = improvement(initial, scores)
            records.append({"image": Path(row["image"]).name, "category": row["category"],
                            "object_id": row["object_id"], "guide": row["guide"], "baseline": initial,
                            "truth_sha256": row["truth_sha256"], "gesture_sha256": row["gesture_mask_sha256"],
                            "variants": variants})
            print(f"{len(records)}/{len(rows)} {records[-1]['image']} {row['guide']}", flush=True)
    summary = {}
    for method in records[0]["variants"]:
        scores = [row["variants"][method]["reduction"] for row in records]
        scores = [value for value in scores if value is not None]
        summary[method] = {"median_error_reduction": median(scores), "gestures_85": sum(v >= .85 for v in scores),
                           "regressions": sum(v < 0 for v in scores)}
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": records, "summary": summary,
                        "blind_set_opened": False, "seconds": monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    options = parser.parse_args()
    run(options.plan, options.result)
