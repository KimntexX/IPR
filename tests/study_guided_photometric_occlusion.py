"""Audit a smooth photometric model for frame-spanning selections with occlusions."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_inverse_prompt import broad
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import improvement, quality


def basis(x,y):
    return np.column_stack((np.ones_like(x),x,y,x*x,x*y,y*y,x*x*x,x*x*y,x*y*y,y*y*y))


def photometry(rgb):
    value=np.log1p(rgb.astype(np.float32)/8)
    return np.stack((value.mean(2),value[:,:,0]-value[:,:,1],value[:,:,2]-value[:,:,1]),axis=2)


def anchors(mask):
    yy,xx=np.nonzero(mask[::12,::12])
    if len(xx)>50000:
        chosen=np.linspace(0,len(xx)-1,50000,dtype=np.int64)
        yy,xx=yy[chosen],xx[chosen]
    return yy*12,xx*12


def iterate_fit(phi,truth):
    learn=np.ones(len(phi),np.float64)
    for _ in range(4):
        scale=np.sqrt(learn)[:,None]
        weights=np.linalg.lstsq(phi*scale,truth*scale,rcond=None)[0]
        residual=truth-phi@weights
        spread=float(np.median(np.abs(residual[:,0])))*1.4826+.03
        normal=np.sqrt((residual[:,0]/spread)**2+(residual[:,1]/.16)**2+(residual[:,2]/.16)**2)
        learn=1/np.maximum(1,normal/2.5)
    return weights


def predict(rgb,guide,minimum_edges):
    active,geometry=broad(guide)
    if minimum_edges==1:
        active=.25<=geometry["fraction"]<=.93 and geometry["substantial_frame_edges"]>=1
    result={"original":guide,"photometric_add":guide,"photometric_both":guide}
    if not active:
        return result,{"applied":False,"geometry":geometry}
    h,w=guide.shape
    guard=max(32,round(min(h,w)*.012))
    py,px=anchors(~dilate(~guide,guard))
    ny,nx=anchors(~dilate(guide,guard))
    if min(len(px),len(nx))<150:
        return result,{"applied":False,"geometry":geometry,"reason":"insufficient_samples"}
    to_x=lambda x:x.astype(np.float64)/(max(1,w-1)/2)-1
    to_y=lambda y:y.astype(np.float64)/(max(1,h-1)/2)-1
    trusted=photometry(rgb[py,px,None,:])[:,0,:]
    negative=photometry(rgb[ny,nx,None,:])[:,0,:]
    pf,nf=basis(to_x(px),to_y(py)),basis(to_x(nx),to_y(ny))
    polynomial=iterate_fit(pf[::2],trusted[::2])
    positive_error=trusted[1::2]-pf[1::2]@polynomial
    negative_error=negative-nf@polynomial
    cloud_limit=float(np.clip(np.percentile(np.linalg.norm(positive_error[:,1:],axis=1),95)*1.8,.10,.46))
    pos_level=float(np.percentile(positive_error[:,0],8))
    neg_level=float(np.percentile(negative_error[:,0],55))
    if not np.isfinite(polynomial).all() or pos_level-neg_level<.10:
        return result,{"applied":False,"geometry":geometry,"reason":"not_a_smooth_lighter_target",
                       "positive_floor":pos_level,"negative_median":neg_level}
    threshold=(pos_level+neg_level)*.5
    support=dilate(guide,round(max(h,w)*.22))
    confident=np.zeros_like(guide)
    impossible=np.zeros_like(guide)
    axis=to_x(np.arange(w))
    for y in range(0,h,32):
        stop=min(h,y+32)
        height=stop-y
        grid=basis(np.tile(axis,height),np.repeat(to_y(np.arange(y,stop)),w))
        estimated=(grid@polynomial).reshape(height,w,3)
        error=photometry(rgb[y:stop])-estimated
        color_distance=np.linalg.norm(error[:,:,1:],axis=2)
        acceptable=error[:,:,0]>=threshold
        confident[y:stop]=acceptable&(color_distance<=cloud_limit)&support[y:stop]
        impossible[y:stop]=(error[:,:,0]<neg_level)&(color_distance>cloud_limit)
    result["photometric_add"]=guide|confident
    result["photometric_both"]=(guide|confident)&~impossible
    return result,{"applied":True,"geometry":geometry,"positive_floor":pos_level,"negative_median":neg_level,
                   "chromatic_threshold":cloud_limit,"positive_samples":len(px),"background_samples":len(nx)}


def run(plan_path,output):
    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    minimum_edges=plan.get("minimum_edges",2)
    if minimum_edges not in (1,2):
        raise ValueError("Expected a one-edge or two-edge geometry gate")
    for file,digest in plan["hashes"].items():
        if sha256(file)!=digest:
            raise ValueError(f"Frozen input changed: {file}")
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    process,start=psutil.Process(),monotonic()
    summary,records={},{}
    for label,rows in cohorts.items():
        records[label],last=[],None
        for row in rows:
            if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
                raise RuntimeError("Photometry study exceeded resource budget")
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            variants,condition=predict(rgb,guide,minimum_edges)
            first=quality(guide,truth)
            details=reference_features(truth,guide) if condition["applied"] else None
            scores={}
            for name,mask in variants.items():
                if condition["applied"]:
                    errs=quality(mask,truth)
                    scores[name]={**errs,"reduction":improvement(first,errs),
                                  "detail":boundary_scores(mask,details)}
                else:
                    scores[name]={**first,"reduction":improvement(first,first)}
            records[label].append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                                   "category":row["category"],"truth_sha256":row["truth_sha256"],
                                   "gesture_sha256":row["gesture_mask_sha256"],"condition":condition,"variants":scores})
            print(f"{label} {len(records[label])}/{len(rows)}: {condition['applied']}",flush=True)
        active=[r for r in records[label] if r["condition"]["applied"]]
        summary[label]={"active":len(active),"scores":{}}
        for arm in ("photometric_add","photometric_both"):
            values=[row["variants"][arm]["reduction"] for row in active if row["variants"][arm]["reduction"] is not None]
            summary[label]["scores"][arm]={"median_on_active":median(values) if values else None,
                                           "active_at_85":sum(x>=.85 for x in values),
                                           "active_regressions":sum(x<0 for x in values)}
    guide=np.memmap(plan["arm_guide"],dtype=np.bool_,mode="r",shape=(6959,4639))
    active,geometry=broad(guide)
    if active or (minimum_edges==1 and geometry["fraction"]>=.25 and geometry["substantial_frame_edges"]>=1):
        raise ValueError("The arm diagnostic unexpectedly entered the photometric route")
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"applied":False,"geometry":geometry},"reserved_test_opened":False,
                       "seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
