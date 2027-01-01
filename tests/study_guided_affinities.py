"""Reconstruct a native contour from local image affinities and cached proposals."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
import torch.nn.functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_joint_coverage import make_models
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality


def propagate(image, prior, base, editable, contrast, iterations, device):
    probability = torch.as_tensor(prior, device=device)
    fixed = torch.as_tensor(base, dtype=torch.float32, device=device)
    allowed = torch.as_tensor(editable, device=device)
    if contrast:
        rgb = torch.as_tensor(image.copy(), dtype=torch.float32, device=device)
        rgb = torch.log1p(rgb/8).permute(2,0,1)
        # Average across a 3×3 support before estimating the transition cost.
        linear = F.avg_pool2d(rgb[None],3,stride=1,padding=1,count_include_pad=False)[0]
        horizontal = .025+.975*torch.exp(-((linear[:,:,1:]-linear[:,:,:-1])**2).mean(0)/.0225)
        vertical = .025+.975*torch.exp(-((linear[:,1:]-linear[:,:-1])**2).mean(0)/.0225)
    else:
        horizontal = torch.ones_like(fixed[:,:-1])
        vertical = torch.ones_like(fixed[:-1,:])
    diagonal = torch.full_like(fixed,.17)
    diagonal[:,1:] += horizontal
    diagonal[:,:-1] += horizontal
    diagonal[1:,:] += vertical
    diagonal[:-1,:] += vertical
    current = torch.where(allowed,probability,fixed)
    for _ in range(iterations):
        update = .17*probability
        update[:,1:] += horizontal*current[:,:-1]
        update[:,:-1] += horizontal*current[:,1:]
        update[1:,:] += vertical*current[:-1,:]
        update[:-1,:] += vertical*current[1:,:]
        current = torch.where(allowed,update/diagonal,fixed)
    if not torch.isfinite(current).all():
        raise ValueError("Nonfinite probability")
    return (current>=.5).cpu().numpy()


def apply(rgb, guide, sam_global, sam_tiled, cascade, plan, budget):
    base = sam_tiled
    outer = dilate(base,plan["reach"])
    inner = ~dilate(~base,plan["reach"])
    disagreement = (base!=guide)|(base!=sam_global)|(base!=cascade)
    editable = outer&~inner&(dilate(disagreement,4)|(dilate(base,4)&dilate(~base,4)))
    prior = (.36*base+.24*sam_global+.23*guide+.17*cascade).astype(np.float32)
    masks = {"sam_tiled":base,"plain":base.copy(),"edge_aware":base.copy()}
    h,w = base.shape
    size, halo, iterations = 384, plan["iterations"]+1, plan["iterations"]
    device = torch.device("cuda")
    for y in range(0,h,size):
        for x in range(0,w,size):
            y1,x1 = min(y+size,h),min(x+size,w)
            core = np.s_[y:y1,x:x1]
            if not editable[core].any():
                continue
            budget()
            top,left = max(0,y-halo),max(0,x-halo)
            area = np.s_[top:min(h,y1+halo),left:min(w,x1+halo)]
            center = np.s_[y-top:y1-top,x-left:x1-left]
            for method in ("plain","edge_aware"):
                tile = propagate(rgb[area],prior[area],base[area],editable[area],
                                 method=="edge_aware",iterations,device)
                masks[method][core] = tile[center]
    return masks


def run(plan_path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    process,start = psutil.Process(),monotonic()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Affinity study exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Affinity study exceeded process budget")

    joint = read_json(Path(plan["joint_result"]))
    lookup = {(r["object_id"],r["guide"]):r for r in joint["records"]}
    rows = load_cases(read_json(Path(plan["confirmation"])))
    records,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            if row["object_id"]!=last:
                rgb,truth = read_object([row])
                last=row["object_id"]
            guide = raster(row)
            witness = lookup[row["object_id"],row["guide"]]
            if sha256(witness["mask_cache"])!=witness["mask_cache_sha256"]:
                raise ValueError("Prediction cache changed")
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                raise ValueError("Reference or guide changed")
            area = bounding_crop(guide)
            with np.load(witness["mask_cache"],allow_pickle=False) as cached:
                shape = tuple(cached["shape"])
                if tuple(cached["area"])!=(area[0].start,area[0].stop,area[1].start,area[1].stop) or shape!=guide[area].shape:
                    raise ValueError("Crop changed")
                proposals = [np.unpackbits(cached[k],count=np.prod(shape)).reshape(shape).astype(bool) for k in
                             ("sam_global","sam_tiles_majority","cascade_global_local")]
            masks = apply(rgb[area],guide[area],*proposals,plan,budget)
            initial = quality(guide,truth)
            features = reference_features(truth,guide)
            result = {}
            for name,mask in masks.items():
                full=guide.copy()
                full[area]=mask
                counts=quality(full,truth)
                result[name]={**counts,"reduction":improvement(initial,counts),
                              "detail":boundary_scores(full,features)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "baseline":initial,"variants":result,"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"]})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb,truth,guide,full,features,masks,proposals
        arm_case=plan["diagnostic"]
        size=(6959,4639)
        rgb=np.memmap(arm_case["rgb"],dtype=np.uint8,mode="r",shape=(*size,3))
        guide=np.memmap(arm_case["guide"],dtype=np.bool_,mode="r",shape=size)
        region=bounding_crop(guide)
        sam,cascade=make_models(plan,budget)(rgb[region],guide[region])
        options=apply(rgb[region],guide[region],sam["global"],sam["tiles_majority"],cascade["global_local"],plan,budget)
        vx,vy,_,_=arm_case["view"]
        x0,y0,x1,y1=plan["arm_focus_xyxy"]
        ay,ax=region[0].start,region[1].start
        focus=np.s_[vy+y0-ay:vy+y1-ay,vx+x0-ax:vx+x1-ax]
        with Image.open(plan["draft"]) as im:
            target=np.asarray(im)[y0:y1,x0:x1]
        active=guide[region][focus]
        missed=(target==255)&~active
        arm={}
        for name,mask in options.items():
            patch=mask[focus]
            arm[name]={"missing_recovered":int((patch&missed).sum()),
                       "background_added":int((patch&~active&(target==0)).sum())}
    summary={}
    for name in records[0]["variants"]:
        variants=[r["variants"][name] for r in records]
        values=[r["reduction"] for r in variants if r["reduction"] is not None]
        thin=[r["detail"]["thin_retained"]/r["detail"]["thin_total"] for r in variants if r["detail"]["thin_total"]]
        summary[name]={"median_reduction":median(values),"gestures_at_85":sum(x>=.85 for x in values),
                       "regressions":sum(x<0 for x in values),"thin_retained_median":median(thin)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"missing":int(missed.sum()),"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    arguments=parser.parse_args()
    run(arguments.plan,arguments.result)
