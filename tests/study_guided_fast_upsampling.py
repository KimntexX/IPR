"""Use native photo detail to upsample a frozen SAM soft mask."""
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
from study_guided_cutout_classical import box_sum
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop,prompts,quality
from study_guided_sam_multi_proposal import prompt_variants


def weak_logits(predictor,rgb,guide):
    image,coarse,box=prompts(rgb,guide)
    _,mask,points,labels,_=next(item for item in prompt_variants(coarse,box) if item[0]=="weak_mask")
    predictor.set_image(image)
    try:
        prediction,scores,_=predictor.predict(mask_input=mask,point_coords=points,point_labels=labels,
                                               multimask_output=False,return_logits=True)
        if not np.isfinite(prediction).all() or not np.isfinite(scores).all():
            raise ValueError("Invalid SAM prediction")
        return prediction[0],image,box
    finally:
        predictor.reset_predictor()


def coefficients(colors,soft,radius,epsilon):
    n=(2*radius+1)**2

    def average(values):
        return box_sum(values,radius)/n

    means=[average(x) for x in colors]
    mean_p=average(soft)
    cov=np.stack([average(plane*soft)-avg*mean_p for plane,avg in zip(colors,means,strict=True)],axis=-1)
    if len(colors)==1:
        variance=np.maximum(average(colors[0]**2)-means[0]**2,0)+epsilon
        slopes=cov/variance[...,None]
    else:
        h,w=soft.shape
        mat=np.empty((h,w,len(colors),len(colors)),np.float32)
        for i,p in enumerate(colors):
            for j in range(i,len(colors)):
                c=average(p*colors[j])-means[i]*means[j]
                if i==j:
                    c=np.maximum(c,0)+epsilon
                mat[...,i,j]=mat[...,j,i]=c
        slopes=np.linalg.solve(mat,cov[...,None])[...,0]
    intercept=mean_p-(slopes*np.stack(means,axis=-1)).sum(axis=-1)
    return [average(slopes[...,i]) for i in range(len(colors))],average(intercept)


def planes(photo,mode):
    value=photo.astype(np.float32)/255
    if mode=="luma":
        return ((.2126*value[...,0]+.7152*value[...,1]+.0722*value[...,2]),)
    return tuple(value[...,i] for i in range(3))


def lift(small,photo,soft,mode,prescribed_radius):
    h,w=soft.shape
    radius=min(prescribed_radius,max(1,min(h,w)//3))
    slopes,bias=coefficients(planes(small,mode),soft,radius,.0025)
    dims=photo.shape[1::-1]

    def expand(field):
        return np.array(Image.fromarray(field).resize(dims,Image.Resampling.BILINEAR))

    estimate=expand(bias)
    for slope,plane in zip(slopes,planes(photo,mode),strict=True):
        estimate+=expand(slope)*plane
    return estimate


def variants(predictor,rgb,guide,radius,bound):
    logits,image,box=weak_logits(predictor,rgb,guide)
    dims=guide.shape[::-1]
    aligned=Image.fromarray(logits).crop(box)
    first=np.asarray(aligned.resize(dims,Image.Resampling.BILINEAR))>0
    low_size=tuple(max(1,(k+1)//2) for k in aligned.size)
    small=np.asarray(Image.fromarray(image).crop(box).resize(low_size,Image.Resampling.BOX))
    low=np.asarray(aligned.resize(low_size,Image.Resampling.BILINEAR))
    probability=1/(1+np.exp(-np.clip(low/3,-12,12)))
    writable=dilate(first,bound)&dilate(~first,bound)
    result={"weak_single":first}
    for flavor in ("luma","rgb"):
        fit=lift(small,rgb,probability,flavor,radius)
        if not np.isfinite(fit).all():
            raise ValueError("Nonfinite guided interpolation")
        result[f"{flavor}_free"]=fit>.5
        result[f"{flavor}_limited"]=np.where(writable,fit>.5,first)
    return result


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
    network=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["sam_weights"],device="cuda",
                        apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(network,max_hole_area=0,max_sprinkle_area=0)
    prior=read_json(Path(plan["weak_result"]))
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}

    def assay(rgb,guide,truth,witness):
        before=quality(guide,truth)
        results=variants(predictor,rgb,guide,plan["radius"],plan["band"])
        detail=reference_features(truth,guide)
        measured={k:metrics(mask,truth,before,detail) for k,mask in results.items()}
        if measured["weak_single"]!=witness:
            raise ValueError("Frozen weak mask did not reproduce")
        return before,measured

    records={}
    with torch.inference_mode():
        for name,rows in cohorts.items():
            records[name]=[]
            last=None
            for row,witness in zip(rows,prior["records"][name],strict=True):
                if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
                    raise MemoryError("Upsampling study exceeded resource budget")
                if row["object_id"]!=last:
                    rgb,truth=read_object([row])
                    last=row["object_id"]
                if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                    raise ValueError("Benchmark row changed")
                before,measured=assay(rgb,raster(row),truth,witness["variants"]["weak_single"])
                records[name].append({**{k:witness[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                      "before":before,"variants":measured})
                print(name,len(records[name]),round(measured["rgb_limited"]["reduction"],3),flush=True)
        case=plan["diagnostic"]
        dims=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*dims,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=dims)
        area=bounding_crop(guide)
        x,y,_,_=case["view"]
        x0,y0,x1,y1=plan["arm_focus_xyxy"]
        focus=np.s_[y+y0-area[0].start:y+y1-area[0].start,x+x0-area[1].start:x+x1-area[1].start]
        labels=np.full(guide[area].shape,128,np.uint8)
        with Image.open(plan["draft"]) as mask:
            labels[focus]=np.asarray(mask)[y0:y1,x0:x1]
        before,measured=assay(rgb[area],guide[area],labels,prior["arm_9539"]["variants"]["weak_single"])
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),"plan_sha256":sha256(plan_path),
        "records":records,"summary":{k:summarize(rows,tuple(rows[0]["variants"])) for k,rows in records.items()},
        "arm_9539":{"before":before,"variants":measured,"provisional_reference":True},
        "reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output)
