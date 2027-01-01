"""Evaluate one frozen guided mask model against independently reviewed real gestures."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch

from audit_guided_cutout_independent import audit
from click_segmentation import sha256, write_json
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_weak_native import variants_from, weak_prompt
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_edge_points import refine
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def case_fingerprint(case, source):
    """Bind the reviewed revision, both gestures and the locked source identity."""
    metadata = json.dumps({"case": case, "source": source}, sort_keys=True,
                          ensure_ascii=False, separators=(",", ":"))
    return hashlib.sha256(metadata.encode("utf-8")).hexdigest()


def load_locked(plan):
    kit = Path(plan["kit"])
    catalog = read_json(kit/"catalogue.json")
    catalog_by_id = {row["id"]: row for row in catalog["cases"]}
    cases, _ = audit(kit)
    by_id = {row["case_id"]: row for row in cases}
    selected = plan["case_ids"]
    if len(selected) < 2 or len(set(selected)) != len(selected) or set(selected) - by_id.keys():
        raise ValueError("Frozen evaluation needs its selected reviewed cases and both real gestures")
    banned = {key: set(plan["development_identities"][key])
              for key in ("capture_id", "leakage_group", "source_sha256")}
    for case_id in selected:
        case = by_id[case_id]
        source = catalog_by_id[case_id]
        if case_fingerprint(case, source) != plan["frozen_cases"][case_id]:
            raise ValueError(f"Reserved annotation revision changed: {case_id}")
        ref = case["reference"]
        if case["leakage_group"] in banned["leakage_group"] or case["capture_id"] in banned["capture_id"]:
            raise ValueError("Frozen test shares a camera session or capture with development")
        if ref["source_sha256"] in banned["source_sha256"]:
            raise ValueError("Frozen test shares source pixels with development")
        for kind, gesture in case["gestures"].items():
            if sha256(gesture["truth"]) != gesture["truth_sha256"]:
                raise ValueError(f"Saved test gesture changed: {case_id}")
            yield {
                **ref, "case_id": case_id, "image": source["image"], "guide": kind,
                "capture_id": case["capture_id"], "native_size": ref["oriented_size"],
                "entries": [item for item in gesture["entries"] if item["kind"] != "click"],
                "gesture_path": gesture["truth"],
                "gesture_sha256": gesture["truth_sha256"], "gesture_revision": gesture["revision"],
            }


def load_assistant_annotations(plan):
    """Load a separately reported reserve drawn from photos by Codex."""
    index = Path(plan["assistant_manifest"])
    guides_file = Path(plan["assistant_guides"])
    catalog_file = Path(plan["kit"]) / "catalogue.json"
    fingerprints = {Path(name).resolve(): digest for name,digest in plan["hashes"].items()}
    for file in (index, guides_file, catalog_file):
        if fingerprints.get(file.resolve()) != sha256(file):
            raise ValueError(f"Missing or changed frozen input: {file}")
    bundle = read_json(index)
    if (bundle["human_verified"] or not bundle["produced_without_model_prediction"]
            or not bundle["excluded_from_training_and_candidate_selection"]
            or bundle["guides_frozen_sha256"] != sha256(guides_file)):
        raise ValueError("Unexpected provenance of assistant annotations")
    sources = {row["id"]: row for row in read_json(catalog_file)["cases"]}
    guides = {row["id"]: row for row in read_json(guides_file)["cases"]}
    references = {row["case_id"]: row for row in bundle["records"]}
    selected = plan["case_ids"]
    if len(selected) < 2 or len(set(selected)) != len(selected) or set(selected) - references.keys():
        raise ValueError("Frozen evaluation needs its complete selected assistant annotations")
    identities = ("capture_id", "leakage_group", "source_sha256")
    development = {key:set(plan["development_identities"][key]) for key in identities}
    for identity in selected:
        source, guide, reference = sources[identity], guides[identity], references[identity]
        if (source["split"] != "test" or reference["human_verified"]
                or any(reference[key] != guide[key] or reference[key] in development[key] for key in identities)
                or any(source[key] != reference[key] for key in identities[:2])):
            raise ValueError(f"Assistant annotation overlaps with development or changes identity: {identity}")
        ref = reference["reference"]
        if sha256(ref["file"]) != ref["sha256"]:
            raise ValueError(f"Frozen detailed mask changed: {identity}")
        for kind, label in (("trace","trace"),("paint","peinture")):
            mask = reference["gesture_masks"][kind]
            if sha256(mask["file"]) != mask["sha256"]:
                raise ValueError(f"Frozen assistant gesture changed: {identity}")
            yield {**{key:reference[key] for key in identities}, "case_id":identity, "object_id":identity,
                   "revision":1, "gesture_revision":1, "native_size":reference["native_size"],
                   "image":source["image"], "guide":label, "entries":guide["gestures"][kind],
                   "truth":ref["file"], "truth_sha256":ref["sha256"],
                   "gesture_path":mask["file"], "gesture_sha256":mask["sha256"]}


def summarise(records):
    groups = {}
    for kind in ("all", "trace", "peinture"):
        rows = [r for r in records if kind == "all" or r["guide"] == kind]
        errors = [r["error_reduction"] for r in rows if r["error_reduction"] is not None]
        if not errors:
            raise ValueError(f"No initial errors to measure for {kind}")
        initial = {name: sum(row["initial"][name] for row in rows) for name in ("false_added", "missing")}
        after = {name: sum(row["result"][name] for row in rows) for name in ("false_added", "missing")}
        groups[kind] = {"gesture_count":len(rows),"scorable_gestures":len(errors),
                        "median_reduction":median(errors),"regressions":sum(e<0 for e in errors),
                        "gestures_at_85_percent":sum(e>=.85 for e in errors),
                        "pooled_reduction":improvement(initial,after),"pooled_initial":initial,"pooled_result":after}
    return groups


MODEL_STAGES = {
    "tiled": ("tiny", "tiny"),
    "local": ("tiny", "tiny"),
    "edge_points": ("tiny", "tiny"),
    "large_global": ("large", None),
    "large_tiled": ("large", "large"),
    "large_then_tiny": ("large", "tiny"),
    "tiny_then_large": ("tiny", "large"),
    "weak_large_then_tiny_guarded": ("large", "tiny"),
}


def frozen_plan(plan):
    """Resolve the single recipe and reject missing test inputs before inference."""
    fingerprints = {Path(name).resolve(): digest for name, digest in plan["hashes"].items()}
    if any(sha256(file) != expected for file, expected in fingerprints.items()):
        raise ValueError("A frozen input changed")
    candidate = plan["candidate"]
    if candidate not in MODEL_STAGES:
        raise ValueError("Expected a single frozen candidate")
    stages = MODEL_STAGES[candidate]
    active = {name for name in stages if name is not None}
    weights = {name: plan["large_weights" if name == "large" else "weights"] for name in active}
    arm = plan["arm_diagnostic"]
    kit_catalog = Path(plan["kit"]) / "catalogue.json"
    for filename in (*weights.values(), arm["rgb"], arm["guide"], arm["reference"], kit_catalog):
        if Path(filename).resolve() not in fingerprints:
            raise ValueError(f"Missing frozen fingerprint for {filename}")
    origin = plan.get("annotation_origin", "human_reviewed")
    loaders = {"human_reviewed": load_locked, "assistant_visual": load_assistant_annotations}
    if origin not in loaders:
        raise ValueError("Unknown independent annotation provenance")
    rows = list(loaders[origin](plan))
    return rows, stages, weights, origin


def candidate_mask(candidate, stages, predictors, rgb, guide, guard):
    global_stage, local_stage = stages
    if candidate == "weak_large_then_tiny_guarded":
        whole = weak_prompt(predictors[global_stage], rgb, guide)
        local, _ = fuse(rgb, whole, predictors[local_stage], guard)
        proposals, _ = variants_from(whole, local["tiles_majority"], local["tiles_agreement"], guide)
        return proposals["native_guarded"]

    area = bounding_crop(guide)
    whole = predict(predictors[global_stage], rgb[area], guide[area])
    if whole is None:
        raise ValueError("Missing independent whole-object prediction")
    local = whole
    if local_stage is not None:
        predictor = predictors[local_stage]
        local = fuse(rgb[area], whole, predictor, guard)[0]["tiles_majority"]
        if candidate in {"local", "edge_points"}:
            local = refine(predictor, rgb[area], guide[area], local, guard)[0][candidate]
    result = guide.copy()
    result[area] = local
    return result


def verify_gesture(row, guide):
    from PIL import Image

    with Image.open(row["gesture_path"]) as image:
        if (image.mode != "L" or image.size != tuple(row["native_size"])
                or not np.array_equal(np.asarray(image), guide.astype(np.uint8)*255)):
            raise ValueError("Recorded geometry diverges from saved gesture")


def measure(guide, truth, result):
    if guide.shape != truth.shape or result.shape != truth.shape or result.dtype != np.bool_:
        raise ValueError("Candidate output is not a native binary mask")
    prior, after = quality(guide,truth), quality(result,truth)
    features = reference_features(truth,guide)
    return {"initial":prior,"result":after,"prediction_sha256":hashlib.sha256(result.tobytes()).hexdigest(),
            "error_reduction":improvement(prior,after),
            "additional_background":after["false_added"]-prior["false_added"],
            "recovered_foreground":prior["missing"]-after["missing"],
            "initial_details":boundary_scores(guide,features),"result_details":boundary_scores(result,features)}


def bracketed_boundary_scores(mask, labels, *, max_gap, stable=8):
    """Check crossings through short unknown gaps bounded by stable opposite labels."""
    if mask.shape != labels.shape or max_gap < 1 or stable < 1:
        raise ValueError("Invalid boundary bracket input")
    scores = {}
    for axis, prediction, reference in (("horizontal", mask, labels), ("vertical", mask.T, labels.T)):
        counts = {"brackets": 0, "wrong_endpoint": 0, "extra_crossings": 0, "single_crossing": 0}
        widths = []
        for predicted, line in zip(prediction, reference, strict=True):
            known = np.flatnonzero(line != 128)
            for index in np.flatnonzero(line[known[1:]] != line[known[:-1]]):
                left, right = known[index:index+2]
                gap = int(right-left-1)
                if not 1 <= gap <= max_gap or left+1 < stable or right+stable > line.size:
                    continue
                if (np.any(line[left-stable+1:left+1] != line[left])
                        or np.any(line[right:right+stable] != line[right])):
                    continue
                counts["brackets"] += 1
                widths.append(gap)
                if predicted[left] != (line[left] == 255) or predicted[right] != (line[right] == 255):
                    counts["wrong_endpoint"] += 1
                elif np.count_nonzero(predicted[left:right] != predicted[left+1:right+1]) == 1:
                    counts["single_crossing"] += 1
                else:
                    counts["extra_crossings"] += 1
        scores[axis] = {**counts, "median_unknown_width_px": median(widths) if widths else None}
    return scores


def measure_arm(plan, evaluate):
    from PIL import Image

    spec = plan["arm_diagnostic"]
    w,h = spec["native_size"]
    rgb = np.memmap(spec["rgb"],dtype=np.uint8,mode="r",shape=(h,w,3))
    guide = np.memmap(spec["guide"],dtype=np.bool_,mode="r",shape=(h,w))
    x0,y0,x1,y1 = spec["reference_roi_xyxy"]
    vx0,vy0,vx1,vy1 = spec["reference_view_xyxy"]
    if not (0 <= vx0 <= x0 < x1 <= vx1 <= w and 0 <= vy0 <= y0 < y1 <= vy1 <= h):
        raise ValueError("Invalid arm reference rectangle")
    with Image.open(spec["reference"]) as source:
        truth_view = np.asarray(source)
    if (truth_view.dtype != np.uint8 or truth_view.shape != (vy1-vy0,vx1-vx0)
            or not np.isin(truth_view,[0,128,255]).all()):
        raise ValueError("Invalid preliminary arm mask")
    left,top,right,bottom = spec["candidate_crop_xyxy"]
    if not (0 <= left <= x0 < x1 <= right <= w and 0 <= top <= y0 < y1 <= bottom <= h):
        raise ValueError("Arm reference lies outside the candidate crop")
    crop = np.s_[top:bottom,left:right]
    truth = np.full((bottom-top,right-left),128,dtype=np.uint8)
    truth[y0-top:y1-top,x0-left:x1-left] = truth_view[y0-vy0:y1-vy0,x0-vx0:x1-vx0]
    predicted = evaluate(rgb[crop],guide[crop])
    focus = np.s_[y0-top:y1-top,x0-left:x1-left]
    boundary_brackets = {
        str(width): {"initial": bracketed_boundary_scores(guide[crop][focus], truth[focus], max_gap=width),
                     "result": bracketed_boundary_scores(predicted[focus], truth[focus], max_gap=width)}
        for width in (12, 24, 48)
    }
    return {"case":"6V1A9539","reference_roi_xyxy":spec["reference_roi_xyxy"],
            "candidate_crop_xyxy":spec["candidate_crop_xyxy"],"human_verified":spec["human_verified"],
            "boundary_brackets":boundary_brackets, **measure(guide[crop],truth,predicted)}


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    rows, stages, weights, origin = frozen_plan(plan)
    candidate = plan["candidate"]
    start, process = monotonic(), psutil.Process()

    def guard():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Independent evaluation exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Independent evaluation exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    predictors = {}
    for stage, letter in (("tiny", "t"), ("large", "l")):
        if stage in weights:
            model = build_sam2(f"configs/sam2.1/sam2.1_hiera_{letter}.yaml", weights[stage], device="cuda",
                               apply_postprocessing=False).eval()
            predictors[stage] = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    def evaluate(rgb,guide):
        guard()
        return candidate_mask(candidate,stages,predictors,rgb,guide,guard)

    records = []
    with torch.inference_mode():
        for row in rows:
            rgb, truth = read_object([row])
            guide = raster(row)
            verify_gesture(row, guide)
            result = evaluate(rgb,guide)
            records.append({
                **{k:row[k] for k in ("case_id","capture_id","leakage_group","guide","source_sha256",
                                       "truth_sha256","object_id","revision","gesture_sha256","gesture_revision")},
                **measure(guide,truth,result),
            })
        arm = measure_arm(plan,evaluate)
    summary = summarise(records)
    score = summary["all"]["pooled_reduction"]
    write_json(output,{"schema_version":2,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"candidate":candidate,
                       "stages":{"global":stages[0],"local":stages[1]},
                       "annotation_origin":origin,"human_verified":origin=="human_reviewed",
                       "arm_9539":arm,"pooled_85_percent_met":score is not None and score>=.85,
                       "records":records,"summary":summary,"seconds":monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path,nargs="?")
    parser.add_argument("--preflight",action="store_true")
    args = parser.parse_args()
    if args.preflight:
        rows, stages, _, origin = frozen_plan(read_json(args.plan))
        print(json.dumps({"gestures":len(rows),"stages":stages,"annotation_origin":origin}))
    elif args.result is None:
        parser.error("An evaluation requires a result file")
    else:
        run(args.plan,args.result)
