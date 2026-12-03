"""Fit a guide-conditioned lit surface from robust local upper intensity samples."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_inverse_prompt import broad
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_photometric_occlusion import anchors,basis,iterate_fit,photometry
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality


def optical_samples(rgb, prior):
    """Select one pooled upper-intensity observation in each compatible tile."""
    h,w=rgb.shape[:2]
    photo=photometry(rgb[::8,::8])
    hh,ww=photo.shape[:2]
    block=max(4,round(max(hh,ww)/22))
    coords,colors=[],[]
    for row in range(0,hh,block):
        for col in range(0,ww,block):
            patch=photo[row:row+block,col:col+block]
            if patch.size < 36:
                continue
            values=patch.reshape((-1,3))
            low,high=np.quantile(values[:,0],[.72,.90])
            pick=values[(values[:,0]>=low)&(values[:,0]<=high)]
            if len(pick)<3:
                continue
            y=(row+(patch.shape[0]-1)*.5)*8
            x=(col+(patch.shape[1]-1)*.5)*8
            coords.append((2*x/max(w-1,1)-1,2*y/max(h-1,1)-1))
            colors.append(np.median(pick,axis=0))
    if not coords:
        return None,0
    x,y=np.asarray(coords).T
    features=basis(x,y)
    colors=np.asarray(colors)
    residual=colors-features@prior
    same=(residual[:,0]>=-.28)&(residual[:,0]<=.45)&(np.linalg.norm(residual[:,1:],axis=1)<=.24)
    count=int(same.sum())
    if count<25:
        return None,count
    return (features[same],colors[same]),count


def propose(rgb,guide):
    _,geometry=broad(guide)
    variants=dict.fromkeys(("lit_seed_only","lit_adapted","lit_adapted_add_only"),guide)
    if not (.25<=geometry["fraction"]<=.93 and geometry["substantial_frame_edges"]>=1):
        return variants,{**geometry,"applied":False,"reason":"geometry"}
    h,w=guide.shape
    margin=max(32,round(min(h,w)*.012))
    py,px=anchors(~dilate(~guide,margin))
    ny,nx=anchors(~dilate(guide,margin))
    if min(len(px),len(nx))<150:
        return variants,{**geometry,"applied":False,"reason":"too_few_samples"}
    xnorm=lambda x:2*x/max(w-1,1)-1
    ynorm=lambda y:2*y/max(h-1,1)-1
    positive=photometry(rgb[py,px,None])[:,0]
    negative=photometry(rgb[ny,nx,None])[:,0]
    context=basis(xnorm(px),ynorm(py))
    prior=iterate_fit(context[::2],positive[::2])
    poserr=positive[1::2]-context[1::2]@prior
    negerr=negative-basis(xnorm(nx),ynorm(ny))@prior
    pos=float(np.quantile(poserr[:,0],.1))
    neg=float(np.quantile(negerr[:,0],.5))
    if not np.isfinite(prior).all() or pos-neg<.1:
        return variants,{**geometry,"applied":False,"reason":"insufficient_light_separation"}
    adapted,count=optical_samples(rgb,prior)
    target=prior
    if adapted is not None:
        feats,colors=adapted
        # The guide anchors the fit so unpainted foreground cannot set the exposure level.
        anchor=np.linspace(0,len(positive)-1,min(200,len(positive)),dtype=np.int32)
        target=iterate_fit(np.concatenate((feats,context[anchor])),np.concatenate((colors,positive[anchor])))
    limit=float(np.clip(np.quantile(np.linalg.norm(poserr[:,1:],axis=1),.95)*1.6,.1,.40))
    lower=max(-.28,(pos+neg)*.5)
    x=xnorm(np.arange(w))
    result=[]
    for coeff in (prior,target):
        mask=np.zeros_like(guide)
        for row in range(0,h,32):
            stop=min(h,row+32)
            n=stop-row
            projected=(basis(np.tile(x,n),np.repeat(ynorm(np.arange(row,stop)),w))@coeff).reshape(n,w,3)
            resid=photometry(rgb[row:stop])-projected
            mask[row:stop]=(resid[:,:,0]>=lower)&(np.linalg.norm(resid[:,:,1:],axis=2)<=limit)
        result.append(mask)
    variants.update(lit_seed_only=result[0],lit_adapted=result[1],lit_adapted_add_only=guide|result[1])
    return variants,{**geometry,"applied":True,"accepted_tiles":count,"adapted":adapted is not None,
                     "lower_luma":lower,"chromatic_limit":limit,"bright_separation":pos-neg}


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    prior_path=raw/"b5-guided-sam-weak-native-result-v001-20261126T132332Z.json"
    plan,prior=read_json(plan_path),read_json(prior_path)
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    records={}
    start,process=monotonic(),psutil.Process()
    for group,rows in groups.items():
        records[group]=[]
        for row,witness in zip(rows,prior["records"][group],strict=True):
            if monotonic()-start>600 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
                raise RuntimeError("Optical-surface study exceeded resource budget")
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                raise ValueError("Frozen case changed")
            rgb,truth=read_object([row])
            guide=raster(row)
            before=quality(guide,truth)
            if before!=witness["before"]:
                raise ValueError("Guide geometry differs")
            masks,gate=propose(rgb,guide)
            features=reference_features(truth,guide) if gate["applied"] else None
            variants={key:metrics(mask,truth,before,features) for key,mask in masks.items()}
            records[group].append({**{k:witness[k] for k in ("object_id","image","guide","truth_sha256","gesture_sha256")},
                                   "before":before,"variants":variants,"gate":gate})
            print(group,witness["image"],witness["guide"],gate.get("reason","applied"),flush=True)
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-optical-surface-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                       "plan_sha256":sha256(plan_path),"prior_sha256":sha256(prior_path),
                       "summary":{c:summarize(rows,tuple(rows[0]["variants"])) for c,rows in records.items()},
                       "records":records,"reference_used_in_prediction":False,
                       "arm_9539":"Out of scope: local foreground not attached to frame",
                       "reserved_test_opened":False,"seconds":monotonic()-start})
    print(output,flush=True)


if __name__=="__main__":
    run()
