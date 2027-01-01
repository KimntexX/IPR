"""Compare two SAM masks using native-resolution colour contrast at their edges."""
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
from study_guided_occlusion_brackets import metrics, summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, prompts, quality
from study_guided_sam_multi_proposal import prompt_variants


def predict_pair(predictor, rgb, guide):
    pixels, coverage, box = prompts(rgb, guide)
    predictor.set_image(pixels)
    by_name = {}
    try:
        for name, mask, points, labels, multi in prompt_variants(coverage, box):
            if name not in {"official", "weak_mask"}:
                continue
            out, estimated, _ = predictor.predict(mask_input=mask, point_coords=points, point_labels=labels,
                                                  multimask_output=multi, return_logits=True)
            if not np.isfinite(out).all() or not np.isfinite(estimated).all():
                raise ValueError("Nonfinite prediction")
            scaled = Image.fromarray(out[0]).crop(box).resize(guide.shape[::-1], Image.Resampling.BILINEAR)
            by_name[name] = np.asarray(scaled) > 0
    finally:
        predictor.reset_predictor()
    return by_name["official"], by_name["weak_mask"]


def edge_evidence(rgb, mask, radius):
    """Measure cross-edge contrast relative to texture within each side."""
    look = np.zeros(mask.shape, dtype=np.float32)
    borders = np.zeros_like(mask)
    h, w = mask.shape
    for dy, dx in ((0, 1), (1, 0), (1, 1), (1, -1)):
        # Bound temporary RGB differences to a narrow stripe.
        for band in range(0, h, 160):
            accumulate_edge(rgb, mask, radius, dx, dy, band, look, borders)
    return look, borders


def accumulate_edge(rgb, mask, radius, dx, dy, band, look, borders):
    h,w = mask.shape
    y0 = max(band, 2*abs(dy)*radius)
    y1 = min(band+160, h-2*abs(dy)*radius)
    x0, x1 = 2*abs(dx)*radius, w-2*abs(dx)*radius
    if y1 <= y0 or x1 <= x0:
        return
    left = np.s_[y0-dy*radius:y1-dy*radius, x0-dx*radius:x1-dx*radius]
    far_left = np.s_[y0-2*dy*radius:y1-2*dy*radius, x0-2*dx*radius:x1-2*dx*radius]
    right = np.s_[y0+dy*radius:y1+dy*radius, x0+dx*radius:x1+dx*radius]
    far_right = np.s_[y0+2*dy*radius:y1+2*dy*radius, x0+2*dx*radius:x1+2*dx*radius]
    crop = np.s_[y0:y1, x0:x1]
    crossed = (mask[left] != mask[right]) & (mask[left] == mask[far_left]) & (mask[right] == mask[far_right])
    change = np.max(np.abs(rgb[right]-rgb[left]), axis=2)
    texture = np.max(np.abs(rgb[left]-rgb[far_left]), axis=2) + np.max(np.abs(rgb[right]-rgb[far_right]), axis=2)
    local = (change/(12+texture)) * crossed
    look[crop] = np.maximum(look[crop], np.minimum(local, 4.))
    borders[crop] |= crossed


def tile_choices(image, official, weak, tile, stride, radius):
    disagree = official ^ weak
    neighborhood = dilate(disagree, 4*radius)
    rgb = image.astype(np.int16)
    base, base_edge = edge_evidence(rgb, official, radius)
    alternate, alternate_edge = edge_evidence(rgb, weak, radius)
    h, w = disagree.shape
    preference = np.zeros(disagree.shape, np.float32)
    scores = []
    for y in range(0, h, stride):
        for x in range(0, w, stride):
            y1, x1 = min(h, y+tile), min(w, x+tile)
            block = np.s_[y:y1, x:x1]
            if np.count_nonzero(disagree[block]) < 24:
                continue
            near = neighborhood[block]
            a = base_edge[block] & near
            b = alternate_edge[block] & near
            if min(a.sum(), b.sum()) < 24:
                continue
            difference = float(alternate[block][b].mean() - base[block][a].mean())
            if abs(difference) < .05:
                continue
            length_y, length_x = y1-y, x1-x
            yy = np.minimum(np.arange(1,length_y+1),np.arange(length_y,0,-1)).clip(max=stride//2)
            xx = np.minimum(np.arange(1,length_x+1),np.arange(length_x,0,-1)).clip(max=stride//2)
            preference[block] += difference * np.outer(yy,xx) / (stride//2)**2
            scores.append(difference)
    take = preference > 0
    return np.where(take, weak, official), (official | (weak & take)), (official & (weak | ~take)), {
        "decisive_tiles":len(scores), "tiles_prefer_weak":sum(x>0 for x in scores),
        "different_from_official":int((take & disagree).sum())}


def run(plan_path, output):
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
        if monotonic() - start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4*1024**3:
            raise RuntimeError("Resource budget exceeded")

    net = build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device="cuda",
                     apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(net,max_hole_area=0,max_sprinkle_area=0)
    prior = read_json(Path(plan["previous_result"]))
    cohorts = {"current":load_cases(read_json(Path(plan["confirmation"]))),
               "historical":read_json(Path(plan["historical"]))["records"]}

    def audit(rgb, guide, truth, witness):
        initial = quality(guide, truth)
        features = reference_features(truth,guide)
        first,weak = predict_pair(predictor,rgb,guide)
        # Limit workspace in the edge contrast calculation by sharing one RGB buffer.
        selected, add, remove, tiles = tile_choices(rgb,first,weak,plan["tile"],plan["stride"],plan["radius"])
        masks = {"official":first,"weak_mask_0":weak,"edge_choice":selected,
                 "add_only":add,"remove_only":remove}
        scores = {name:metrics(mask,truth,initial,features) for name,mask in masks.items()}
        if scores["official"] != witness["variants"]["official"]:
            raise RuntimeError("Frozen standard result changed")
        old_weak = next(p for p in witness["proposals"] if p["id"]=="weak_mask_0")
        if any(scores["weak_mask_0"][key]!=old_weak[key] for key in scores["weak_mask_0"]):
            raise RuntimeError("Frozen weaker prompt changed")
        return initial,scores,tiles

    records = {}
    with torch.inference_mode():
        for cohort, rows in cohorts.items():
            records[cohort] = []
            previous = None
            for row,witness in zip(rows,prior["records"][cohort],strict=True):
                guard()
                if row["object_id"] != previous:
                    rgb,truth = read_object([row])
                    previous = row["object_id"]
                if (row["truth_sha256"],row["gesture_mask_sha256"]) != (witness["truth_sha256"],witness["gesture_sha256"]):
                    raise RuntimeError("Development data changed")
                initial,scores,tiles = audit(rgb,raster(row),truth,witness)
                records[cohort].append({**{k:witness[k] for k in ("object_id","image","guide","truth_sha256","gesture_sha256")},
                                        "before":initial,"variants":scores,"tiles":tiles})
                print(f"{cohort} {len(records[cohort])}/{len(rows)}",flush=True)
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
        initial,scores,tiles = audit(rgb[crop],guide[crop],truth,prior["arm_9539"])
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,
                       "summary":{c:summarize(rows,tuple(rows[0]["variants"])) for c,rows in records.items()},
                       "arm_9539":{"before":initial,"variants":scores,"tiles":tiles,"provisional_reference":True},
                       "reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
