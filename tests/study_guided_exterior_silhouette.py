"""Fit smooth exterior lighting and recover the holes in dark silhouettes."""
import argparse
from datetime import datetime,timezone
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
from study_guided_photometric_occlusion import anchors,basis,iterate_fit
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality


def log_rgb(rgb):
    return np.log1p(rgb.astype(np.float32)/8.)


def fit_exterior(rgb, guide, guard):
    height,width=guide.shape
    py,px=anchors(~dilate(~guide,guard))
    ny,nx=anchors(~dilate(guide,guard))
    audit={"foreground_samples":len(px),"background_samples":len(nx)}
    if min(len(px),len(nx)) < 150:
        return None,{**audit,"reason":"insufficient_samples"}

    def normalize(x,size):
        return x.astype(np.float64)*2/max(size-1,1)-1

    bg=log_rgb(rgb[ny,nx])
    fg=log_rgb(rgb[py,px])
    outside=basis(normalize(nx,width),normalize(ny,height))
    inside=basis(normalize(px,width),normalize(py,height))
    training=(nx//96 + ny//96) % 2 == 0
    if min(training.sum(),(~training).sum())<75:
        return None,{**audit,"reason":"insufficient_spatial_test_samples"}
    surface=iterate_fit(outside[training],bg[training])
    difference_bg=bg[~training]-outside[~training]@surface
    difference_fg=fg-inside@surface
    # Use only the two strongest exterior channels. The weakest channel is
    # often near the noise floor and uninformative about optical attenuation.
    selected=np.argsort(np.median(bg[training],axis=0))[-2:]
    nominal=np.median(difference_bg[:,selected],axis=1)
    shadow=np.median(difference_fg[:,selected],axis=1)
    lit_floor=float(np.percentile(nominal,15))
    dark_median=float(np.median(shadow))
    width_bg=float(np.percentile(nominal,85)-lit_floor)
    audit.update({"selected_channels":selected.tolist(),"background_floor":lit_floor,
                  "foreground_median":dark_median,"background_spread_central_70":width_bg})
    if not np.isfinite(surface).all() or lit_floor-dark_median < .30 or width_bg>.45:
        return None,{**audit,"reason":"background_not_smooth_or_target_not_darker"}
    return (surface,selected,lit_floor,dark_median),audit


def propose(rgb,guide,minimum_ratio=0.):
    _,geometry=broad(guide)
    names=("guide","remove_lit_holes","silhouette_near")
    neutral=dict.fromkeys(names,guide)
    if not (.04<=geometry["fraction"]<=.55 and geometry["substantial_frame_edges"]>=1):
        return neutral,{"applied":False,"geometry":geometry,"reason":"geometry"}
    h,w=guide.shape
    fit,audit=fit_exterior(rgb,guide,max(16,round(min(h,w)*.009)))
    if fit is None:
        return neutral,{"applied":False,"geometry":geometry,**audit}
    surface,selected,light,dark=fit
    separation=light-dark
    spread=audit["background_spread_central_70"]
    if separation < minimum_ratio*max(spread,.01):
        return neutral,{"applied":False,"geometry":geometry,"reason":"weak_relative_separation",**audit}
    keep_threshold=(dark+light)/2
    add_threshold=.75*dark+.25*light
    certain_near=dilate(guide,round(min(h,w)*.025))
    holes=np.zeros_like(guide)
    added=np.zeros_like(guide)
    xs=np.arange(w)*2/max(1,w-1)-1
    for y in range(0,h,32):
        end=min(h,y+32)
        ys=np.arange(y,end)*2/max(1,h-1)-1
        coords=basis(np.tile(xs,len(ys)),np.repeat(ys,w))
        expected=(coords @ surface[:,selected]).reshape(end-y,w,2)
        residual=np.mean(log_rgb(rgb[y:end])[:,:,selected]-expected,axis=2)
        holes[y:end]=guide[y:end]&(residual>=keep_threshold)
        added[y:end]=certain_near[y:end]&~guide[y:end]&(residual<add_threshold)
    cut=guide&~holes
    return {"guide":guide,"remove_lit_holes":cut,"silhouette_near":cut|added}, {
        "applied":True,"geometry":geometry,"attenuation_threshold":keep_threshold,
        "extension_threshold":add_threshold,**audit}


def run(plan_path,output):
    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    prior=read_json(Path(plan["audit_result"]))["records"]
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    records={}
    for name,rows in cohorts.items():
        records[name]=[]
        last=None
        for row,witness in zip(rows,prior[name],strict=True):
            if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
                raise RuntimeError("Exterior fitting study exceeded resource budget")
            key=("object_id","guide","truth_sha256")
            if any(row[k]!=witness[k] for k in key) or row["gesture_mask_sha256"]!=witness["gesture_sha256"]:
                raise ValueError("Development annotations changed")
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            before=quality(guide,truth)
            if before!=witness["before"]:
                raise ValueError("Initial mask changed")
            predictions,gate=propose(rgb,guide,plan.get("minimum_ratio",0.))
            details=reference_features(truth,guide) if gate["applied"] else None
            report={k:metrics(m,truth,before,details) for k,m in predictions.items()}
            records[name].append({k:witness[k] for k in (*key,"image","gesture_sha256")}
                                 |{"before":before,"variants":report,"gate":gate})
            print(name,len(records[name]),gate.get("reason","applied"),flush=True)
    guide=np.memmap(plan["diagnostic"]["guide"],dtype=np.bool_,mode="r",shape=(6959,4639))
    _,geometry=broad(guide)
    if geometry["substantial_frame_edges"]:
        raise ValueError("Diagnostic arm entered exterior-model gate")
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,
                       "summary":{c:summarize(rows,tuple(rows[0]["variants"])) for c,rows in records.items()},
                       "arm_9539":{"applied":False,"geometry":geometry},"reserved_test_opened":False,
                       "seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
