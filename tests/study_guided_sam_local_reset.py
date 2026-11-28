"""Recover native contour detail without inheriting the global model's mask prompt."""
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
from study_guided_joint_coverage import ceiling
from study_guided_sam_cross_capacity import stored
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def merge(large, local_from_guide, tiny_whole, guide, radius):
    scope = dilate(large,radius) & dilate(~large,radius)
    outer_support = dilate(guide,32)
    common = np.where(scope & (local_from_guide==tiny_whole),local_from_guide,large)
    additions = large | (scope & outer_support & local_from_guide & tiny_whole)
    return {"large_tiled":large,"local_reset":np.where(scope,local_from_guide,large),
            "dual_support":common,"dual_additions":additions}


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Guide-reset study exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Guide-reset study exceeded process budget")

    def load(arch,weights):
        model=build_sam2(f"configs/sam2.1/sam2.1_hiera_{arch}.yaml",weights,device="cuda",
                         apply_postprocessing=False).eval()
        return SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)

    tiny=load("t",plan["tiny_weights"])
    joint=read_json(Path(plan["joint_result"]))
    wide=read_json(Path(plan["capacity_result"]))
    def key(r):
        return r["object_id"],r["guide"]
    tiny_cache={key(row):row for row in joint["records"]}
    large_cache={key(row):row for row in wide["records"]}
    rows=load_cases(read_json(Path(plan["confirmation"])))
    records,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            if row["object_id"]!=last:
                rgb,labels=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            area=bounding_crop(guide)
            raw,gesture=rgb[area],guide[area]
            large=stored(large_cache[key(row)],area,("large_tiled",))["large_tiled"]
            whole=stored(tiny_cache[key(row)],area,("sam_global",))["sam_global"]
            local=fuse(raw,gesture,tiny,budget)[0]["tiles_majority"]
            masks=merge(large,local,whole,gesture,plan["radius"])
            initial=quality(guide,labels)
            features=reference_features(labels,guide)
            scores={}
            for name,mask in masks.items():
                native=guide.copy()
                native[area]=mask
                values=quality(native,labels)
                if name=="large_tiled" and any(v!=large_cache[key(row)]["variants"][name][k] for k,v in values.items()):
                    raise ValueError("Frozen Large baseline changed")
                scores[name]={**values,"reduction":improvement(initial,values),
                              "detail":boundary_scores(native,features)}
            outer=quality(gesture,labels[area])
            bound=ceiling(gesture,(*masks.values(),local,whole),labels[area],features["thin"][area])
            for code,num in outer.items():
                bound[code]+=initial[code]-num
            bound["reduction"]=improvement(initial,bound)
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "variants":scores,"baseline":initial,"oracle":bound,"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"]})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb,labels,guide,native,features,large,whole,local,masks,raw,gesture
        case=plan["diagnostic"]
        shape=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area=bounding_crop(guide)
        raw,gesture=rgb[area],guide[area]
        wide_model=load("l",plan["large_weights"])
        coarse=predict(wide_model,raw,gesture)
        small=predict(tiny,raw,gesture)
        if coarse is None or small is None:
            raise ValueError("Missing diagnostic global proposal")
        wide=fuse(raw,coarse,wide_model,budget)[0]["tiles_majority"]
        local=fuse(raw,gesture,tiny,budget)[0]["tiles_majority"]
        masks=merge(wide,local,small,gesture,plan["radius"])
        x,y,_,_=case["view"]
        fx0,fy0,fx1,fy1=plan["arm_focus_xyxy"]
        dx,dy=area[1].start,area[0].start
        focus=np.s_[y+fy0-dy:y+fy1-dy,x+fx0-dx:x+fx1-dx]
        with Image.open(plan["draft"]) as image:
            truth=np.asarray(image)[fy0:fy1,fx0:fx1]
        before=gesture[focus]
        missing=(truth==255)&~before
        arm={name:{"missing_recovered":int((mask[focus]&missing).sum()),
                   "background_added":int((mask[focus]&~before&(truth==0)).sum())} for name,mask in masks.items()}
    summary={}
    for name in records[0]["variants"]:
        variants=[r["variants"][name] for r in records]
        values=[r["reduction"] for r in variants if r["reduction"] is not None]
        fine=[r["detail"]["thin_retained"]/r["detail"]["thin_total"] for r in variants if r["detail"]["thin_total"]]
        summary[name]={"median_reduction":median(values),"gestures_at_85":sum(s>=.85 for s in values),
                       "regressions":sum(s<0 for s in values),"thin_median":median(fine)}
    values=[r["oracle"]["reduction"] for r in records if r["oracle"]["reduction"] is not None]
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"summary":summary,"records":records,
                       "oracle":{"median":median(values),"gestures_at_85":sum(s>=.85 for s in values)},
                       "arm":{"reference_reviewed":False,"missing":int(missing.sum()),"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
