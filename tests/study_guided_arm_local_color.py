"""Probe local foreground/background color evidence on the provisional arm boundary."""
from datetime import datetime,timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_independent import bracketed_boundary_scores,measure
from prepare_guided_cutout import read_json
from study_guided_arm_pairwise_proposals import replay
from study_guided_cutout_cnn import dilate
from study_guided_sam_mask import quality


def channels(rgb):
    log=np.log1p(rgb.astype(np.float32)/8)
    return np.stack((log.mean(axis=2),log[:,:,0]-log[:,:,1],log[:,:,1]-log[:,:,2]),axis=2)


def local_color_score(rgb,seed):
    features=channels(rgb)
    h,w=seed.shape
    score=np.zeros(seed.shape,np.float32)
    confidence=np.zeros(seed.shape,np.float32)
    inside=~dilate(~seed,10)
    outside=~dilate(seed,10)
    band=dilate(seed,32)&dilate(~seed,32)
    window,side=80,32
    for top in range(0,h,side):
        for left in range(0,w,side):
            patch=np.s_[top:min(h,top+side),left:min(w,left+side)]
            if not band[patch].any():
                continue
            context=np.s_[max(top-window,0):min(top+side+window,h),
                          max(left-window,0):min(left+side+window,w)]
            local=features[context][::3,::3]
            fg=local[inside[context][::3,::3]]
            bg=local[outside[context][::3,::3]]
            if min(len(fg),len(bg))<75:
                continue
            means=np.median(fg,axis=0),np.median(bg,axis=0)
            variation=(np.median(np.abs(fg-means[0]),axis=0)+np.median(np.abs(bg-means[1]),axis=0))*.7413
            deviation=np.maximum(variation,np.array([.14,.12,.12]))
            separation=float(np.linalg.norm((means[0]-means[1])/deviation))
            if separation<1.25:
                continue
            pixels=features[patch]
            losses=[np.minimum(np.abs((pixels-mean)/deviation),4.).sum(axis=2) for mean in means]
            score[patch]=losses[1]-losses[0]
            confidence[patch]=separation
    return score,band&(confidence>=1.25)


def propose(rgb,seed):
    score,valid=local_color_score(rgb,seed)
    remove=valid&(score<=-1.0)
    add=valid&(score>=1.0)
    # Require local agreement across at least three-by-three pixels.
    remove=~dilate(~remove,1)
    add=~dilate(~add,1)
    return {"base":seed,"remove_only":seed&~remove,"add_only":seed|add,"both":(seed|add)&~remove},int(valid.sum())


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-multi-proposal-plan-v001-20261126T123218Z.json"
    prior_path=raw/"b5-guided-arm-pairwise-proposals-v001-20261127T112713Z.json"
    pre=max(Path("build-patch_detection").glob("independent-qualification-preflight-*.json"))
    plan,prior=read_json(plan_path),read_json(prior_path)
    a=read_json(pre)["arm_diagnostic"]
    for src in (a["guide"],a["rgb"],a["reference"],plan["large_weights"]):
        if sha256(src)!=plan["hashes"][src]:
            raise ValueError("Frozen source changed")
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
            raise RuntimeError("Arm test exceeded resource budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device="cuda",apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    with torch.inference_mode():
        masks=replay(predictor,rgb,guide,roi,guard)
    best=prior["best_single"]
    chosen=masks[best["id"]]
    if quality(chosen,truth)!={k:best[k] for k in ("missing","false_added")}:
        raise ValueError("Frozen arm mask did not reproduce")
    photo=rgb[roi]
    variants={}
    for name in ("official_0",best["id"]):
        output,valid=propose(photo,masks[name])
        variants[name]={"validated_support_pixels":valid,"results":{}}
        for key,mask in output.items():
            variants[name]["results"][key]={**measure(guide[roi],truth,mask),
                                           "uncertainty_brackets":bracketed_boundary_scores(mask,truth,max_gap=24)}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-arm-local-color-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                      "prior_sha256":sha256(prior_path),"model_plan_sha256":sha256(plan_path),
                      "geometry_plan_sha256":sha256(pre),"pilot":"Arm only, best mask selected by provisional reference in prior study",
                      "reference_used_in_color_proposal":False,"input_window_xyxy":a["reference_roi_xyxy"],
                      "reserved_test_opened":False,"variants":variants,"seconds":monotonic()-start})
    print(output,flush=True)
    for name,v in variants.items():
        print(name,{k:x["error_reduction"] for k,x in v["results"].items()},flush=True)


if __name__=="__main__":
    run()
