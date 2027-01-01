"""Measure mask proposals generated from the image before seeing the user gesture."""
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
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop,quality


def overlap(guide, proposal):
    common=int((guide&proposal).sum())
    area=int(proposal.sum())
    total=int((guide|proposal).sum())
    return common/max(1,total), common/max(1,area), common


def arbitration(seed, proposals, scores):
    ranked=[]
    for idx,(mask,confidence) in enumerate(zip(proposals,scores,strict=True)):
        iou,inside,common=overlap(seed,mask)
        if common>=32 and inside>=.35:
            ranked.append((iou,confidence,idx,inside))
    ranked.sort(reverse=True)
    if not ranked:
        return {"best":seed,"union":seed,"bounded_union":seed,"union_holes":seed}, [], []
    initial=ranked[0]
    best=proposals[initial[2]] if initial[0]>=.22 else seed
    combined=best.copy()
    chosen=[initial[2]] if initial[0]>=.22 else []
    for _ in range(4):
        current=overlap(seed,combined)[0]
        choices=[]
        for _,confidence,i,inside in ranked:
            if i in chosen or inside<.68:
                continue
            mask=proposals[i]
            trial=overlap(seed,combined|mask)[0]
            if trial>current+.018:
                choices.append((trial,confidence,i))
        if not choices:
            break
        _,_,next_id=max(choices)
        combined|=proposals[next_id]
        chosen.append(next_id)
    if initial[0]>=.22:
        hole_mask=seed & ~dilate(best,3)
        holes=np.zeros_like(seed)
        for _,_,i,inside in ranked:
            if i!=initial[2] and inside<.65 and not (proposals[i]&best).any():
                holes|=proposals[i]&hole_mask
        sharpened=combined & ~holes
    else:
        sharpened=combined
    bounded=combined & dilate(seed,max(4,round(min(seed.shape)*.02)))
    return {"best":best,"union":combined,"bounded_union":bounded,"union_holes":sharpened}, ranked, chosen


def side_image(rgb,side):
    image=Image.fromarray(rgb)
    image.thumbnail((side,side),Image.Resampling.BOX)
    return np.array(image)


def audit(low,guide,truth,props,extra=None):
    size=tuple(low.shape[1::-1])
    seed=np.asarray(Image.fromarray(guide).resize(size,Image.Resampling.NEAREST))
    proposals=[p["segmentation"] for p in props]
    confidence=[p["predicted_iou"] for p in props]
    variants,ranked,chosen=arbitration(seed,proposals,confidence)

    def native(mask):
        return np.asarray(Image.fromarray(mask).resize(guide.shape[::-1],Image.Resampling.NEAREST))

    first=quality(guide,truth)
    reference=reference_features(truth,guide)
    result={"guide":guide}
    for name,mask in variants.items():
        result[name]=guide if mask is seed else native(mask)
    union=seed.copy()
    shared=seed.copy()
    for _,_,i,_ in ranked:
        union|=proposals[i]
        shared&=proposals[i]
    if not ranked:
        # Preserve native contour even where the nearest-neighbor proxy differs.
        result["eligible_pixel_ceiling"]=guide
    else:
        # The original native guide is an admissible proposal at every pixel.
        result["eligible_pixel_ceiling"]=((native(union)|guide)&(truth==255))|(native(shared)&guide)
    info = {}
    if extra is not None:
        proposed,info=extra(low,guide,props)
        result.update(proposed)
    return first,{k:metrics(v,truth,first,reference) for k,v in result.items()}, {**info,
        "raw_proposals":len(props),"eligible_proposals":len(ranked),"indices_in_union":chosen,
        "best_guide_iou":ranked[0][0] if ranked else None}


def run(plan_path,output,*,create_extra=None):
    from sam2.automatic_mask_generator import SAM2AutomaticMaskGenerator
    from sam2.build_sam import build_sam2

    plan=read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    started,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()
    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["weights"],device="cuda",
                       apply_postprocessing=False).eval()
    generator=SAM2AutomaticMaskGenerator(model,points_per_side=plan["points"],points_per_batch=4,
                                         pred_iou_thresh=.75,stability_score_thresh=.88,crop_n_layers=0)

    def budget():
        if monotonic()-started>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Image-only proposal study exceeded system budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Image-only proposal study exceeded process budget")

    extra=None if create_extra is None else create_extra(model,plan)
    captures={"current":load_cases(read_json(Path(plan["confirmation"]))),
              "historical":read_json(Path(plan["historical"]))["records"]}
    witness=read_json(Path(plan["audit_result"]))["records"]
    records={}
    with torch.inference_mode():
        for cohort,rows in captures.items():
            records[cohort]=[]
            last,previous_source=None,None
            for row,prior in zip(rows,witness[cohort],strict=True):
                budget()
                if row["object_id"]!=last:
                    rgb,truth=read_object([row])
                    last=row["object_id"]
                if row["source_sha256"]!=previous_source:
                    low=side_image(rgb,plan["side"])
                    props=generator.generate(low)
                    previous_source=row["source_sha256"]
                if (row["truth_sha256"],row["gesture_mask_sha256"])!=(prior["truth_sha256"],prior["gesture_sha256"]):
                    raise ValueError("Changed benchmark row")
                callback=None if extra is None else lambda low,guide,props:extra(rgb,low,guide,props)
                first,variants,details=audit(low,raster(row),truth,props,callback)
                if first!=prior["before"]:
                    raise ValueError("Frozen gesture changed")
                records[cohort].append({**{k:prior[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                        "before":first,"variants":variants,"proposals":details})
                print(cohort,len(records[cohort]),details["raw_proposals"],details["eligible_proposals"],flush=True)
        raw=plan["diagnostic"]
        shape=(6959,4639)
        rgb=np.memmap(raw["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide=np.memmap(raw["guide"],dtype=np.bool_,mode="r",shape=shape)
        crop=bounding_crop(guide)
        x,y,_,_=raw["view"]
        x0,y0,x1,y1=plan["arm_focus_xyxy"]
        focus=np.s_[y+y0-crop[0].start:y+y1-crop[0].start,x+x0-crop[1].start:x+x1-crop[1].start]
        truth=np.full(guide[crop].shape,128,np.uint8)
        with Image.open(plan["draft"]) as im:
            truth[focus]=np.asarray(im)[y0:y1,x0:x1]
        low=side_image(rgb[crop],plan["side"])
        callback=None if extra is None else lambda low,guide,props:extra(rgb[crop],low,guide,props)
        first,variants,details=audit(low,guide[crop],truth,generator.generate(low),callback)
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
        "plan_sha256":sha256(plan_path),"records":records,
        "summary":{k:summarize(rows,tuple(rows[0]["variants"])) for k,rows in records.items()},
        "arm_9539":{"before":first,"variants":variants,"proposals":details,"provisional_reference":True},
        "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"reserved_test_opened":False,"seconds":monotonic()-started})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output)
