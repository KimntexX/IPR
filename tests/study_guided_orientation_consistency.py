"""Audit SAM contour consistency under reversible photo and gesture transformations."""
import argparse
from datetime import datetime,timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster,read_object
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_fast_upsampling import weak_logits
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop,quality


def transform(array,quarter_turns,mirror):
    rotated=np.rot90(array,quarter_turns,axes=(0,1))
    return rotated[:,::-1] if mirror else rotated


def restore(array,quarter_turns,mirror):
    unflipped=array[:,::-1] if mirror else array
    return np.rot90(unflipped,-quarter_turns,axes=(0,1))


def variants(predictor,rgb,gesture,guard):
    votes=np.zeros(gesture.shape,np.uint8)
    accumulated=np.zeros(gesture.shape,np.float32)
    masks={}
    for turn,mirror,name in ((0,False,"weak_single"), (0,True,"mirror"), (1,False,"left"),
                             (2,False,"half_turn"), (3,False,"right")):
        guard()
        image=transform(rgb,turn,mirror)
        entry=transform(gesture,turn,mirror)
        logits,_,box=weak_logits(predictor,image,entry)
        large=np.asarray(Image.fromarray(logits).crop(box).resize(entry.shape[::-1],Image.Resampling.BILINEAR))
        original=restore(large,turn,mirror)
        mask=original>0
        masks[name]=mask
        votes+=mask
        accumulated+=np.clip(original,-8,8)
    base=masks["weak_single"]
    choose=votes>=3
    masks["majority"]=choose
    masks["clipped_mean"]=accumulated>0
    masks["strong_change"]=np.where((votes>=4)|(votes<=1),choose,base)
    return masks,votes


def run(plan_path,output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    plan=read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()
    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["weights"],device="cuda",
                      apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)

    def guard():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Consistency study exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Consistency study exceeded process budget")

    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    prior=read_json(Path(plan["prior"]))
    assets=Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)

    def measure(rgb,guide,truth,expected,name):
        first=quality(guide,truth)
        detail=reference_features(truth,guide)
        masks,vote=variants(predictor,rgb,guide,guard)
        metrics_by_name={k:metrics(mask,truth,first,detail) for k,mask in masks.items()}
        if metrics_by_name["weak_single"]!=expected:
            raise RuntimeError("Baseline changed")
        reachable=((guide|(vote>0))&(truth==255))|(guide&(vote==5))
        metrics_by_name["pixel_ceiling"]=metrics(reachable,truth,first,detail)
        cache=assets/(name+".npz")
        data={k:np.packbits(mask.reshape(-1)) for k,mask in masks.items()
              if k in ("weak_single","majority","clipped_mean","strong_change")}
        np.savez_compressed(cache,shape=guide.shape,**data)
        h=np.bincount(vote.ravel(),minlength=6)
        return first,metrics_by_name,{"cache":str(cache),"cache_sha256":sha256(cache),"vote_histogram":h.tolist()}

    records={}
    with torch.inference_mode():
        for group,rows in cohorts.items():
            records[group]=[]
            last=None
            for row,witness in zip(rows,prior["records"][group],strict=True):
                guard()
                if row["object_id"]!=last:
                    rgb,truth=read_object([row])
                    last=row["object_id"]
                if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                    raise ValueError("Benchmark changed")
                name=f'{group}-{row["object_id"]}-{row["guide"]}'
                before,measured,info=measure(rgb,raster(row),truth,witness["variants"]["weak_single"],name)
                records[group].append({**{k:witness[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                       "before":before,"variants":measured,**info})
                print(group,len(records[group]),round(measured["majority"]["reduction"],3),flush=True)
        raw=plan["diagnostic"]
        size=(6959,4639)
        rgb=np.memmap(raw["rgb"],dtype=np.uint8,mode="r",shape=(*size,3))
        guide=np.memmap(raw["guide"],dtype=np.bool_,mode="r",shape=size)
        crop=bounding_crop(guide)
        x,y,_,_=raw["view"]
        x0,y0,x1,y1=plan["arm_focus_xyxy"]
        focus=np.s_[y+y0-crop[0].start:y+y1-crop[0].start,x+x0-crop[1].start:x+x1-crop[1].start]
        truth=np.full(guide[crop].shape,128,np.uint8)
        with Image.open(plan["draft"]) as im:
            truth[focus]=np.asarray(im)[y0:y1,x0:x1]
        before,measured,info=measure(rgb[crop],guide[crop],truth,prior["arm_9539"]["variants"]["weak_single"],"6V1A9539")
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),"plan_sha256":sha256(plan_path),
        "records":records,"summary":{name:summarize(rows,tuple(rows[0]["variants"])) for name,rows in records.items()},
        "arm_9539":{"before":before,"variants":measured,"provisional_reference":True,**info},
        "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("plan",type=Path)
    p.add_argument("output",type=Path)
    args=p.parse_args()
    run(args.plan,args.output)
