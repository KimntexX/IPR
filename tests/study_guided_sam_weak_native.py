"""Apply native Tiny tiles to a weaker Large mask prompt."""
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
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_inverse_prompt import broad
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_sam_adapter_tiles import preserve_structure
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, prompts, quality
from study_guided_sam_multi_proposal import prompt_variants
from study_guided_sam_tiles import fuse


def weak_prompt(predictor, rgb, guide):
    image, coarse, box = prompts(rgb, guide)
    _, mask, points, labels, _ = next(arm for arm in prompt_variants(coarse,box) if arm[0]=="weak_mask")
    predictor.set_image(image)
    try:
        values, scores, _ = predictor.predict(mask_input=mask,point_coords=points,point_labels=labels,
                                               multimask_output=False,return_logits=True)
        if not np.isfinite(values).all() or not np.isfinite(scores).all():
            raise ValueError("Invalid model result")
        return np.asarray(Image.fromarray(values[0]).crop(box).resize(guide.shape[::-1],Image.Resampling.BILINEAR)) > 0
    finally:
        predictor.reset_predictor()


def variants_from(seed, tiled, agreement, guide):
    lock, info = broad(guide)
    safe = preserve_structure(tiled,guide,lock)
    return {"weak_single":seed, "native_tiles":tiled, "native_agreement":agreement,
            "native_add_only":seed|tiled, "native_guarded":safe}, info


def run(plan_path, output, *, create_extra=None):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, expected in plan["hashes"].items():
        if sha256(path) != expected:
            raise ValueError(f"Frozen input changed: {path}")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    start, process = monotonic(), psutil.Process()

    def guard():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Native pipeline exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise MemoryError("Native pipeline exceeded process budget")

    def load(size, weights):
        model = build_sam2(f"configs/sam2.1/sam2.1_hiera_{size}.yaml",weights,device="cuda",
                           apply_postprocessing=False).eval()
        return SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)

    large, tiny = load("l",plan["large_weights"]), load("t",plan["tiny_weights"])
    extra = None if create_extra is None else create_extra(plan, guard)
    previous = read_json(Path(plan["previous_result"]))
    cohorts = {"current":load_cases(read_json(Path(plan["confirmation"]))),
               "historical":read_json(Path(plan["historical"]))["records"]}

    def score(rgb, guide, truth, expected):
        seed = weak_prompt(large,rgb,guide)
        before = quality(guide,truth)
        reference = reference_features(truth,guide)
        standard = metrics(seed,truth,before,reference)
        if standard != expected:
            raise ValueError("Weak prompt changed since frozen experiment")
        local, audit = fuse(rgb,seed,tiny,guard,tile=plan["tile"],stride=plan["stride"],halo=plan["halo"])
        masks, geometry = variants_from(seed,local["tiles_majority"],local["tiles_agreement"],guide)
        if extra is not None:
            masks.update(extra(rgb, guide, masks))
        return before, {k:metrics(m,truth,before,reference) for k,m in masks.items()}, {**audit,"geometry":geometry}

    records = {}
    with torch.inference_mode():
        for group, rows in cohorts.items():
            records[group] = []
            previous_photo = None
            for row, witness in zip(rows,previous["records"][group],strict=True):
                guard()
                if row["object_id"] != previous_photo:
                    rgb,truth = read_object([row])
                    previous_photo = row["object_id"]
                if (row["truth_sha256"],row["gesture_mask_sha256"]) != (witness["truth_sha256"],witness["gesture_sha256"]):
                    raise ValueError("Development data changed")
                first, scores, audit = score(rgb,raster(row),truth,witness["variants"]["weak_single"])
                records[group].append({**{k:witness[k] for k in ("object_id","image","guide","truth_sha256","gesture_sha256")},
                                       "before":first,"variants":scores,"tiles":audit})
                print(f"{group} {len(records[group])}/{len(rows)}, {audit['attempted']} tiles",flush=True)
        case = plan["diagnostic"]
        dims = (6959,4639)
        rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*dims,3))
        guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=dims)
        crop = bounding_crop(guide)
        x,y,_,_ = case["view"]
        x0,y0,x1,y1 = plan["arm_focus_xyxy"]
        focus = np.s_[y+y0-crop[0].start:y+y1-crop[0].start, x+x0-crop[1].start:x+x1-crop[1].start]
        truth = np.full(guide[crop].shape,128,np.uint8)
        with Image.open(plan["draft"]) as image:
            truth[focus] = np.asarray(image)[y0:y1,x0:x1]
        first,scores,audit = score(rgb[crop],guide[crop],truth,previous["arm_9539"]["variants"]["weak_single"])
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,
                       "summary":{c:summarize(rows,tuple(rows[0]["variants"])) for c,rows in records.items()},
                       "arm_9539":{"before":first,"variants":scores,"tiles":audit,"provisional_reference":True},
                       "reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
