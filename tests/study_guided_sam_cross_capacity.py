"""Separate SAM model capacity at the whole-object and native-tile stages."""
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
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def stored(entry, area, names):
    if sha256(entry["mask_cache"]) != entry["mask_cache_sha256"]:
        raise ValueError("Frozen prediction cache changed")
    with np.load(entry["mask_cache"], allow_pickle=False) as cache:
        shape = tuple(cache["shape"])
        if tuple(cache["area"]) != (area[0].start,area[0].stop,area[1].start,area[1].stop):
            raise ValueError("Frozen crop changed")
        return {name:np.unpackbits(cache[name], count=np.prod(shape)).reshape(shape).astype(bool) for name in names}


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    process,start=psutil.Process(),monotonic()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Cross-capacity study exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Cross-capacity study exceeded process budget")

    predictors={}
    for name,letter,checkpoint in (("large","l",plan["large_weights"]),("tiny","t",plan["tiny_weights"])):
        model=build_sam2(f"configs/sam2.1/sam2.1_hiera_{letter}.yaml",checkpoint,device="cuda",
                         apply_postprocessing=False).eval()
        predictors[name]=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)

    def tiled(rgb,proposal,which):
        return fuse(rgb,proposal,predictors[which],budget)[0]["tiles_majority"]

    tiny=read_json(Path(plan["joint_result"]))
    large=read_json(Path(plan["capacity_result"]))
    key=lambda r:(r["object_id"],r["guide"])
    originals={key(r):r for r in tiny["records"]}
    recent={key(r):r for r in large["records"]}
    rows=load_cases(read_json(Path(plan["confirmation"])))
    records,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            area=bounding_crop(guide)
            base=stored(originals[key(row)],area,("sam_global","sam_tiles_majority"))
            raised=stored(recent[key(row)],area,("large_global","large_tiled"))
            masks={"tiny_tiled":base["sam_tiles_majority"],"large_tiled":raised["large_tiled"],
                   "large_then_tiny":tiled(rgb[area],raised["large_global"],"tiny"),
                   "tiny_then_large":tiled(rgb[area],base["sam_global"],"large")}
            initial=quality(guide,truth)
            features=reference_features(truth,guide)
            estimates={}
            for name,mask in masks.items():
                final=guide.copy()
                final[area]=mask
                counts=quality(final,truth)
                baseline_name={"tiny_tiled":"tiny_tiles_majority","large_tiled":"large_tiled"}.get(name)
                if baseline_name and any(recent[key(row)]["variants"][baseline_name][k]!=v for k,v in counts.items()):
                    raise ValueError("Stored comparison changed")
                estimates[name]={**counts,"reduction":improvement(initial,counts),"detail":boundary_scores(final,features)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "baseline":initial,"variants":estimates,"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"]})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb,truth,guide,final,features,masks,base,raised
        case=plan["diagnostic"]
        shape=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area=bounding_crop(guide)
        whole={name:predict(p,rgb[area],guide[area]) for name,p in predictors.items()}
        if any(mask is None for mask in whole.values()):
            raise ValueError("Missing diagnostic whole mask")
        vx,vy,_,_=case["view"]
        x0,y0,x1,y1=plan["arm_focus_xyxy"]
        dy,dx=area[0].start,area[1].start
        focus=np.s_[vy+y0-dy:vy+y1-dy,vx+x0-dx:vx+x1-dx]
        with Image.open(plan["draft"]) as draft:
            ref=np.asarray(draft)[y0:y1,x0:x1]
        seed=guide[area][focus]
        missing=(ref==255)&~seed
        arm={}
        for first,second in (("large","tiny"),("tiny","large")):
            mask=tiled(rgb[area],whole[first],second)[focus]
            arm[f"{first}_then_{second}"]={"missing_recovered":int((mask&missing).sum()),
                                        "background_added":int((mask&~seed&(ref==0)).sum())}
    summary={}
    for name in records[0]["variants"]:
        estimates=[r["variants"][name] for r in records]
        scores=[v["reduction"] for v in estimates if v["reduction"] is not None]
        thin=[v["detail"]["thin_retained"]/v["detail"]["thin_total"] for v in estimates if v["detail"]["thin_total"]]
        summary[name]={"median_reduction":median(scores),"gestures_at_85":sum(x>=.85 for x in scores),
                       "regressions":sum(x<0 for x in scores),"thin_retained_median":median(thin)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"missing":int(missing.sum()),"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-start,
                       "peak_cuda_bytes":torch.cuda.max_memory_allocated()})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
