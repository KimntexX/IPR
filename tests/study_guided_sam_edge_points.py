"""Test localized SAM prompts selected from image edges at the recorded gesture."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch
from PIL import Image

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import anchors, bounding_crop, improvement, prompts, quality
from study_guided_sam_tiles import fuse, predict


def gradient(rgb):
    pixels = rgb.astype(np.int16)
    gx = np.zeros(rgb.shape[:2], dtype=np.int16)
    gy = np.zeros_like(gx)
    gx[:,1:-1] = np.abs(pixels[:,2:]-pixels[:,:-2]).max(axis=2)
    gy[1:-1] = np.abs(pixels[2:]-pixels[:-2]).max(axis=2)
    return np.maximum(gx, gy)


def border(mask, radius):
    return dilate(mask, radius) & dilate(~mask, radius)


def prompted_patch(predictor, image, guide, prior, edge):
    pixels, coarse, box = prompts(image, prior)
    points, labels = anchors(coarse[0] > 0)
    if not ((labels == 0).any() and (labels == 1).any()):
        return None
    left, top, right, bottom = box
    h, w = guide.shape
    # Compare the same crop and mask prompt, with or without extra native edge points.
    fg = ~dilate(~guide, 2) & ~prior
    bg = ~dilate(guide, 2) & prior
    aligned = border(guide, 7) & dilate(edge & border(guide, 2), 5)
    extras, kinds = [], []
    for label, region in ((1, fg), (0, bg)):
        y, x = np.nonzero(aligned & region)
        if not len(x):
            continue
        # Select spatially distinct confident candidates, independent of the reference.
        values = gradient(image)[y,x]
        available = np.ones(y.size, bool)
        for _ in range(4):
            if not available.any():
                break
            best = int(np.argmax(np.where(available, values, -1)))
            yy, xx = int(y[best]), int(x[best])
            extras.append((left+(xx+.5)*(right-left)/w-.5, top+(yy+.5)*(bottom-top)/h-.5))
            kinds.append(label)
            available &= (y-yy)**2+(x-xx)**2 >= 32**2
    if not extras:
        return None
    predictor.set_image(pixels)
    results = {}
    for name, coords, point_labels in (
        ("local", points, labels),
        ("edge_points", np.vstack([points, np.asarray(extras,np.float32)]),
         np.r_[labels,np.asarray(kinds,np.int32)]),
    ):
        logits, scores, _ = predictor.predict(point_coords=coords, point_labels=point_labels, mask_input=coarse,
                                                multimask_output=False, return_logits=True)
        if not np.isfinite(logits).all() or not np.isfinite(scores).all():
            raise ValueError("Nonfinite local SAM result")
        results[name] = np.asarray(Image.fromarray(logits[0]).crop(box).resize((w,h),Image.Resampling.BILINEAR)) > 0
    predictor.reset_predictor()
    return results


def refine(predictor, rgb, guide, tiled, budget):
    h,w = guide.shape
    g = gradient(rgb)
    on_outline = border(guide, 2)
    threshold = max(12, np.percentile(g[on_outline], 70)) if on_outline.any() else 255
    strong = g >= threshold
    signals = (guide ^ tiled) & dilate(strong & on_outline, 8)
    scope = border(tiled, 48)
    candidates = []
    for y in range(0,h,352):
        for x in range(0,w,352):
            target = np.s_[y:min(y+352,h),x:min(x+352,w)]
            rank = int((signals[target] & scope[target]).sum())
            if rank >= 48:
                candidates.append((rank,y,x))
    masks = {name:tiled.copy() for name in ("tiled","local","edge_points")}
    attempted, accepted = 0, {"local":0,"edge_points":0}
    for _,y,x in sorted(candidates, reverse=True)[:8]:
        budget()
        y1,x1 = min(y+352,h),min(x+352,w)
        top,left = max(0,y-96),max(0,x-96)
        region = np.s_[top:min(h,y1+96),left:min(w,x1+96)]
        target = np.s_[y:y1,x:x1]
        center = np.s_[y-top:y1-top,x-left:x1-left]
        patches = prompted_patch(predictor, rgb[region], guide[region], tiled[region], strong[region])
        if patches is None:
            continue
        attempted += 1
        for name, mask in patches.items():
            edited = mask[center]
            protect = ~scope[target]
            if protect.any() and np.mean(edited[protect] != tiled[target][protect]) > .02:
                continue
            masks[name][target] = np.where(scope[target], edited, tiled[target])
            accepted[name] += 1
    return masks, {"attempted":attempted,"accepted":accepted}


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for file,digest in plan["hashes"].items():
        if sha256(file) != digest:
            raise ValueError(f"Frozen input changed: {file}")
    start, process = monotonic(), psutil.Process()

    def budget():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Edge-point study exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Edge-point study exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)

    def candidates(rgb, guide):
        area = bounding_crop(guide)
        initial = predict(predictor, rgb[area], guide[area])
        if initial is None:
            raise ValueError("Missing global candidate")
        tiled = fuse(rgb[area], initial, predictor, budget)[0]["tiles_majority"]
        result, counts = refine(predictor, rgb[area], guide[area], tiled, budget)
        return area, result, counts

    old = read_json(Path(plan["tiles_baseline"]))["records"]
    baseline = {(r["object_id"],r["guide"]):r["variants"]["tiles_majority"] for r in old}
    rows = load_cases(read_json(Path(plan["confirmation"])))
    records, last = [], None
    with torch.inference_mode():
        for row in rows:
            budget()
            if last != row["object_id"]:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            area, masks, context = candidates(rgb, guide)
            prior = quality(guide, truth)
            reference = reference_features(truth, guide)
            variants = {}
            for name, mask in masks.items():
                full = guide.copy()
                full[area] = mask
                result = quality(full, truth)
                if name == "tiled" and any(v != baseline[row["object_id"],row["guide"]][k] for k,v in result.items()):
                    raise ValueError("Tiled baseline changed")
                variants[name] = {**result, "reduction": improvement(prior,result),
                                  "detail": boundary_scores(full,reference)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                            "baseline":prior,"variants":variants,"patches":context})
            print(f"{len(records)}/{len(rows)} {context}",flush=True)
        del rgb, truth, full, masks, guide, reference
        case = plan["diagnostic"]
        shape = (6959,4639)
        rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area,masks,context = candidates(rgb,guide)
        x0,y0,_,_ = case["view"]
        fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
        box = np.s_[y0+fy0:y0+fy1,x0+fx0:x0+fx1]
        inner = np.s_[box[0].start-area[0].start:box[0].stop-area[0].start,
                      box[1].start-area[1].start:box[1].stop-area[1].start]
        with Image.open(plan["draft"]) as image:
            arm = np.asarray(image)[fy0:fy1,fx0:fx1]
        missing = (arm==255) & ~guide[box]
        diagnostic = {"reference_reviewed":False,"missing":int(missing.sum()),"patches":context,"variants":{}}
        for name,mask in masks.items():
            local = mask[inner]
            diagnostic["variants"][name] = {"missing_recovered":int((local&missing).sum()),
                                             "background_added":int((local&~guide[box]&(arm==0)).sum())}
    summary = {}
    for method in records[0]["variants"]:
        results = [r["variants"][method] for r in records]
        scores = [r["reduction"] for r in results if r["reduction"] is not None]
        detail = [r["detail"] for r in results if r["detail"]["thin_total"]]
        summary[method] = {"median_error_reduction":median(scores),"gestures_85":sum(v>=.85 for v in scores),
                           "regressions":sum(v<0 for v in scores),
                           "thin_retained_median":median(d["thin_retained"]/d["thin_total"] for d in detail)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "diagnostic":diagnostic,"blind_set_opened":False,"seconds":monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
