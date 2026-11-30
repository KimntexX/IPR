"""Fuse SAM proposals with image affinities inside their disagreement."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, prompts, quality
from study_guided_sam_multi_proposal import prompt_variants


def smooth(image, vote, similarity, final_scale, steps):
    """Solve local weighted averaging with fixed foreground/background votes."""
    x = torch.as_tensor(image.copy(), device="cuda").float().permute(2, 0, 1) / 255
    prior = torch.as_tensor(vote.copy(), device="cuda")
    # Keep the original RGB distances and reduce sensitivity to small noise.
    horizontal = torch.exp(-((x[:, :, :-1] - x[:, :, 1:]) ** 2).mean(0) / similarity**2)
    vertical = torch.exp(-((x[:, :-1] - x[:, 1:]) ** 2).mean(0) / similarity**2)
    diagonal = torch.full_like(prior, final_scale)
    diagonal[:, :-1] += horizontal
    diagonal[:, 1:] += horizontal
    diagonal[:-1] += vertical
    diagonal[1:] += vertical
    fixed = (prior <= .01) | (prior >= .99)
    signal = prior
    penalty = final_scale * prior
    for _ in range(steps):
        value = penalty.clone()
        value[:, :-1] += horizontal * signal[:, 1:]
        value[:, 1:] += horizontal * signal[:, :-1]
        value[:-1] += vertical * signal[1:]
        value[1:] += vertical * signal[:-1]
        signal = torch.where(fixed, prior, value / diagonal)
    return signal.cpu().numpy()


def infer(predictor, rgb, guide, guard, plan):
    image, coarse, box = prompts(rgb, guide)
    count = np.zeros(image.shape[:2], dtype=np.uint8)
    group = np.zeros_like(count, dtype=np.float32)
    predictor.set_image(image)
    try:
        for family, mask, points, labels, multi in prompt_variants(coarse, box):
            guard()
            logits, scores, _ = predictor.predict(mask_input=mask, point_coords=points,
                                                   point_labels=labels, multimask_output=multi,
                                                   return_logits=True)
            if not np.isfinite(logits).all() or not np.isfinite(scores).all():
                raise ValueError("Nonfinite model output")
            foreground = logits > 0
            count += foreground.sum(0, dtype=np.uint8)
            group += foreground.mean(0, dtype=np.float32)
            if family == "official":
                standard = logits[0]
    finally:
        predictor.reset_predictor()
    left, top, right, bottom = box
    area = np.s_[top:bottom, left:right]
    plane = image[area]
    votes = count[area].astype(np.float32) / 10.
    balanced = group[area] / 4.

    def native(values):
        return np.asarray(Image.fromarray(values).resize(guide.shape[::-1], Image.Resampling.BILINEAR))

    prior_votes = native(votes)
    standard_native = native(standard[area]) > 0
    result = {"official": standard_native}
    uncertain = (prior_votes > 0) & (prior_votes < 1)
    for name, prior in (("equal_vote", votes), ("equal_family", balanced)):
        baseline = native(prior)
        result[name] = (baseline > .5) | ((baseline == .5) & standard_native)
        filtered = native(smooth(plane, prior, plan["similarity"], plan["data_term"], plan["iterations"]))
        result[f"{name}_edge"] = np.where(uncertain, filtered > .5, result[name])
    return result


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    process, started = psutil.Process(), monotonic()

    def guard():
        if monotonic() - started > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Fusion study exceeded time or RAM budget")
        if process.memory_info().rss > 4 * 1024**3 or torch.cuda.memory_allocated() > 5 * 1024**3:
            raise MemoryError("Fusion study exceeded process budget")

    model = build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml", plan["large_weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    cohorts = {"current": load_cases(read_json(Path(plan["confirmation"]))),
               "historical": read_json(Path(plan["historical"]))["records"]}
    previous = read_json(Path(plan["previous_result"]))
    results = {}

    def audit(rgb, guide, truth, witness):
        before = quality(guide, truth)
        proposals = infer(predictor, rgb, guide, guard, plan)
        reference = reference_features(truth, guide)
        assessed = {name: metrics(mask, truth, before, reference) for name, mask in proposals.items()}
        if assessed["official"] != witness:
            raise RuntimeError("The single mask no longer matches the preceding study")
        return before, assessed

    with torch.inference_mode():
        for cohort, rows in cohorts.items():
            results[cohort] = []
            last = None
            for row, prior in zip(rows, previous["records"][cohort], strict=True):
                guard()
                keys = ("object_id", "guide", "truth_sha256")
                if any(row[k] != prior[k] for k in keys) or row["gesture_mask_sha256"] != prior["gesture_sha256"]:
                    raise ValueError("Gesture or reference changed")
                if row["object_id"] != last:
                    rgb, truth = read_object([row])
                    last = row["object_id"]
                initial, variants = audit(rgb, raster(row), truth, prior["variants"]["official"])
                results[cohort].append({**{key: prior[key] for key in (*keys, "image", "gesture_sha256")},
                                        "before": initial, "variants": variants})
                print(f"{cohort} {len(results[cohort])}/{len(rows)}", flush=True)
        case = plan["diagnostic"]
        shape = (6959, 4639)
        rgb = np.memmap(case["rgb"], dtype=np.uint8, mode="r", shape=(*shape, 3))
        guide = np.memmap(case["guide"], dtype=np.bool_, mode="r", shape=shape)
        crop = bounding_crop(guide)
        x, y, _, _ = case["view"]
        x0, y0, x1, y1 = plan["arm_focus_xyxy"]
        focus = np.s_[y+y0-crop[0].start:y+y1-crop[0].start, x+x0-crop[1].start:x+x1-crop[1].start]
        truth = np.full(guide[crop].shape, 128, dtype=np.uint8)
        with Image.open(plan["draft"]) as image:
            truth[focus] = np.asarray(image)[y0:y1, x0:x1]
        start, arm = audit(rgb[crop], guide[crop], truth, previous["arm_9539"]["variants"]["official"])
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "records": results,
                        "summary": {name: summarize(rows, tuple(rows[0]["variants"])) for name, rows in results.items()},
                        "arm_9539": {"before": start, "variants": arm, "provisional_reference": True},
                        "reserved_test_opened": False, "seconds": monotonic() - started})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
