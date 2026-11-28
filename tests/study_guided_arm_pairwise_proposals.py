"""Audit pairwise composition of the ten published arm proposals."""
from datetime import datetime,timezone
from itertools import combinations
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_independent import bracketed_boundary_scores
from prepare_guided_cutout import read_json
from study_guided_occlusion_brackets import metrics
from study_guided_sam_details import reference_features
from study_guided_sam_mask import prompts,quality
from study_guided_sam_multi_proposal import prompt_variants


def replay(predictor,rgb,guide,roi,guard):
    padded,coarse,box=prompts(rgb,guide)
    result={}
    predictor.set_image(padded)
    try:
        for family,mask,points,labels,multi in prompt_variants(coarse,box):
            guard()
            logits,scores,_=predictor.predict(mask_input=mask,point_coords=points,point_labels=labels,
                                               multimask_output=multi,return_logits=True)
            if not np.isfinite(logits).all() or not np.isfinite(scores).all():
                raise ValueError("SAM response is not finite")
            for index,values in enumerate(logits):
                out=Image.fromarray(values).crop(box).resize(guide.shape[::-1],Image.Resampling.BILINEAR)
                result[f"{family}_{index}"]=np.asarray(out)[roi]>0
    finally:
        predictor.reset_predictor()
    return result


def score_pair(masks,labels,guide):
    before=quality(guide,labels)
    records=[]
    for a,b in combinations(masks,2):
        for name,operator in (("union",np.logical_or),("intersection",np.logical_and)):
            result=operator(masks[a],masks[b])
            records.append({"inputs":[a,b],"rule":name,**metrics(result,labels,before)})
    return sorted(records,key=lambda r:r["false_added"]+r["missing"])


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-multi-proposal-plan-v001-20261126T123218Z.json"
    reference_path=raw/"b5-guided-sam-multi-proposal-result-v001-20261126T123218Z.json"
    m=read_json(plan_path)
    witness=read_json(reference_path)["arm_9539"]
    arm_path=max(Path("build-patch_detection").glob("independent-qualification-preflight-*.json"))
    a=read_json(arm_path)["arm_diagnostic"]
    for path in (a["guide"],a["rgb"],a["reference"],m["large_weights"]):
        if sha256(path)!=m["hashes"][path]:
            raise ValueError("Frozen arm input changed")
    l,t,r,b=a["candidate_crop_xyxy"]
    x0,y0,x1,y1=a["reference_roi_xyxy"]
    vx,vy,*_=a["reference_view_xyxy"]
    w,h=a["native_size"]
    guide=np.memmap(a["guide"],np.bool_,"r",shape=(h,w))[t:b,l:r]
    rgb=np.memmap(a["rgb"],np.uint8,"r",shape=(h,w,3))[t:b,l:r]
    roi=np.s_[y0-t:y1-t,x0-l:x1-l]
    with Image.open(a["reference"]) as image:
        truth=np.asarray(image)[y0-vy:y1-vy,x0-vx:x1-vx]
    start,process=monotonic(),psutil.Process()

    def guard():
        if monotonic()-start>300 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise RuntimeError("Comparison exceeded resource budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",m["large_weights"],device="cuda",apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    with torch.inference_mode():
        masks=replay(predictor,rgb,guide,roi,guard)
    for v in witness["proposals"]:
        if quality(masks[v["id"]],truth)!={k:v[k] for k in ("false_added","missing")}:
            raise ValueError("Frozen witness mask did not reproduce")
    pairs=score_pair(masks,truth,guide[roi])
    best_single=max(witness["proposals"],key=lambda r:r["reduction"])
    best=pairs[0]
    reconstruct=np.logical_or if best["rule"]=="union" else np.logical_and
    first,second=best["inputs"]
    best_pair=reconstruct(masks[first],masks[second])
    before=quality(guide[roi],truth)
    common=np.logical_and.reduce([guide[roi],*masks.values()])
    any_mask=np.logical_or.reduce([guide[roi],*masks.values()])
    ceiling=metrics(common|(any_mask&(truth==255)),truth,before)
    if ceiling["reduction"] != witness["variants"]["pixel_ceiling"]["reduction"]:
        raise ValueError("Frozen oracle does not match")
    details={k:bracketed_boundary_scores(mask,truth,max_gap=24) for k,mask in
             (("initial",guide[roi]),("best_single",masks[best_single["id"]]),("best_pair",best_pair))}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    p=raw/f"b5-guided-arm-pairwise-proposals-v001-{stamp}.json"
    write_json(p,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),"plan_sha256":sha256(plan_path),
                 "witness_sha256":sha256(reference_path),"provisional_reference":True,"reference_guided_diagnostic":True,
                 "arm_plan_sha256":sha256(arm_path),"roi_xyxy":a["reference_roi_xyxy"],"before":before,
                 "best_single":best_single,"best_pair":best,"boundary_brackets":details,"oracle":ceiling,
                 "pairs":pairs,"independent_lot_opened":False,"seconds":monotonic()-start})
    print(p,best,ceiling,flush=True)


if __name__=="__main__":
    run()
