"""Test an inference-only local HR-SegRefiner pass with the SAM mask held outside its boundary."""
import argparse
from datetime import datetime,timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil
import torch
from PIL import Image

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from guided_hr_segrefiner import load_refiner
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_occlusion_brackets import metrics
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop,panel,quality
from study_guided_sam_weak_native import weak_prompt


def positions(length,tile,stride):
    if length < tile:
        raise ValueError("Image smaller than local refinement tile")
    return sorted(set(range(0,length-tile+1,stride)) | {length-tile})


def boundary_tiles(seed, side, stride):
    for y in positions(seed.shape[0],side,stride):
        for x in positions(seed.shape[1],side,stride):
            window = np.s_[y:y+side,x:x+side]
            part = seed[window]
            if 64 < part.sum() < part.size-64:
                yield window


def inference_tiles(model,norm,image,seed,batch_size,guard):
    side = 256
    numbers = list(boundary_tiles(seed,side,160))
    if not numbers:
        return seed.copy(),{"inferred_tiles":0}
    accumulated = np.zeros(seed.shape,np.float32)
    weights = np.zeros_like(accumulated)
    axis = np.minimum(np.arange(1,side+1),np.arange(side,0,-1)).clip(max=48)/48.
    window = np.outer(axis,axis).astype(np.float32)
    device = next(model.parameters()).device
    mean = torch.as_tensor(norm["mean"],dtype=torch.float32,device=device)[None,:,None,None]
    std = torch.as_tensor(norm["std"],dtype=torch.float32,device=device)[None,:,None,None]
    for offset in range(0,len(numbers),batch_size):
        guard()
        entries=numbers[offset:offset+batch_size]
        colors=torch.as_tensor(np.stack([image[area] for area in entries]),dtype=torch.float32,device=device)
        masks=torch.as_tensor(np.stack([seed[area] for area in entries]),dtype=torch.float32,device=device)[:,None]
        with torch.inference_mode():
            rx=(colors.permute(0,3,1,2)-mean)/std
            prob,_=model.p_sample_loop([(masks,rx,None)],[0],device,use_last_step=True)
        p=prob[:,0].cpu().numpy()
        if not np.isfinite(p).all() or p.shape!=(len(entries),side,side):
            raise ValueError("Invalid diffusion tile")
        for area,result in zip(entries,p,strict=True):
            weights[area]+=window
            accumulated[area]+=window*result
    return np.where(weights>0,accumulated>.5*weights,seed),{"inferred_tiles":len(numbers)}


def merge(primary,changed,radius):
    scope=dilate(primary,radius)&dilate(~primary,radius)
    return np.where(scope,changed,primary)


def run(plan_path,output):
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
    assets=Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)

    def guard():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Local diffusion exceeded time or system RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Local diffusion exceeded process budget")

    model,norm=load_refiner(Path(plan["upstream_source"]),Path(plan["weights"]),torch.device("cuda:0"),plan["batch"])
    network=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["sam_weights"],device="cuda",
                        apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(network,max_hole_area=0,max_sprinkle_area=0)
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    previous=read_json(Path(plan["weak_result"]))
    records,cards={},{}

    def evaluate(image,guide,truth,baseline,key):
        before=quality(guide,truth)
        ref=reference_features(truth,guide)
        with torch.inference_mode():
            seed=weak_prompt(predictor,image,guide)
        baseline_now=metrics(seed,truth,before,ref)
        if baseline_now!=baseline:
            raise ValueError("Frozen SAM weak prompt changed")
        territory=bounding_crop(guide|seed)
        began=monotonic()
        patch,audit=inference_tiles(model,norm,image[territory],seed[territory],plan["batch"],guard)
        elapsed=monotonic()-began
        masks={"weak_single":seed}
        for radius in (12,32):
            result=seed.copy()
            result[territory]=merge(seed[territory],patch,radius)
            masks[f"native_{radius}px"]=result
        scores={name:metrics(mask,truth,before,ref) for name,mask in masks.items()}
        cards[key]=panel(assets,key,image[territory],{"Guide":guide[territory],
            **{k:v[territory] for k,v in masks.items()},"Reference":truth[territory]==255})
        return before,scores,{**audit,"inference_seconds":elapsed}

    for cohort,rows in cohorts.items():
        records[cohort]=[]
        witness={(r["object_id"],r["guide"]):r for r in previous["records"][cohort]}
        last=None
        for row in rows:
            image_name=Path(row["image"]).stem.upper()
            if image_name not in plan["samples"]:
                continue
            guard()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            item=witness[last,row["guide"]]
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(item["truth_sha256"],item["gesture_sha256"]):
                raise ValueError("Changed diagnostic")
            key=f'{image_name}-{row["guide"]}'
            before,variants,audit=evaluate(rgb,raster(row),truth,item["variants"]["weak_single"],key)
            records[cohort].append({**{k:item[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                    "before":before,"variants":variants,"tiling":audit})
            print(key,*(round(variants[k]["reduction"],4) for k in variants),audit,flush=True)
    if sum(map(len,records.values()))!=2*len(plan["samples"]):
        raise ValueError("Missing pilot photos")
    raw=plan["diagnostic"]
    shape=(6959,4639)
    rgb=np.memmap(raw["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
    guide=np.memmap(raw["guide"],dtype=np.bool_,mode="r",shape=shape)
    crop=bounding_crop(guide)
    x,y,_,_=raw["view"]
    x0,y0,x1,y1=plan["arm_focus_xyxy"]
    region=np.s_[y+y0-crop[0].start:y+y1-crop[0].start,x+x0-crop[1].start:x+x1-crop[1].start]
    truth=np.full(guide[crop].shape,128,np.uint8)
    with Image.open(plan["draft"]) as image:
        truth[region]=np.asarray(image)[y0:y1,x0:x1]
    before,variants,audit=evaluate(rgb[crop],guide[crop],truth,previous["arm_9539"]["variants"]["weak_single"],"6V1A9539")
    print("6V1A9539",*(round(variants[k]["reduction"],4) for k in variants),audit,flush=True)
    (assets/"index.html").write_text('<!doctype html><html lang="fr"><meta charset="utf-8">'
        '<title>Diffusion locale</title><style>body{background:#20252b;color:#eee;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>Comparatif de diffusion locale</h1>'
        +''.join(f"<h2>{key}</h2><section>{value}</section>" for key,value in cards.items())+'</html>',encoding="utf-8")
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
        "plan_sha256":sha256(plan_path),"records":records,"arm_9539":{"before":before,"variants":variants,
                                                              "tiling":audit,"provisional_reference":True},
        "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
