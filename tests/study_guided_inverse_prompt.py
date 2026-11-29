"""Test inverse prompts for extensive masks while keeping small targets on the usual path."""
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
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def broad(guide):
    """Detect frame-spanning subjects without semantic classes."""
    h,w = guide.shape
    y_margin,x_margin = max(1,round(h*.01)),max(1,round(w*.01))
    edges = (guide[:y_margin].any(0),guide[-y_margin:].any(0),
             guide[:,:x_margin].any(1),guide[:,-x_margin:].any(1))
    coverage = float(guide.mean())
    touched = sum(float(edge.mean()) >= .15 for edge in edges)
    return .25 <= coverage <= .93 and touched >= 2, {"fraction":coverage,"substantial_frame_edges":touched}


def candidates(predictor, rgb, guide, forward, enabled, budget):
    variants = dict.fromkeys(("forward","inverse","structure_protected","auto"),forward)
    if not enabled:
        return variants, {"eligible":False}
    estimate = predict(predictor,rgb,~guide)
    if estimate is None:
        return variants, {"eligible":True,"inverse_available":False}
    inverse = ~fuse(rgb,estimate,predictor,budget)[0]["tiles_majority"]
    core = ~dilate(~guide,64)
    exterior = ~dilate(guide,64)
    guards = [(core,True),(exterior,False)]
    trusted = [(region,positive) for region,positive in guards if region.any()]

    def inconsistency(proposal):
        return float(np.mean([np.mean(proposal[region]!=positive) for region,positive in trusted])) if trusted else 0.

    before, afterwards = inconsistency(forward), inconsistency(inverse)
    chosen = inverse if afterwards + .005 < before else forward
    variants["inverse"] = inverse
    variants["structure_protected"] = (forward | core) & ~exterior
    variants["auto"] = (chosen | core) & ~exterior
    return variants, {"eligible":True,"inverse_available":True,"forward_disagreement":before,
                      "inverse_disagreement":afterwards,"selected_inverse":chosen is inverse}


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

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Inverse prompt study exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise MemoryError("Inverse prompt study exceeded process budget")

    model=build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",plan["sam_weights"],device="cuda",apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    joint=read_json(Path(plan["joint_result"]))
    cached={(r["object_id"],r["guide"]):r for r in joint["records"]}
    witnesses={(r["object_id"],r["guide"]):r["variants"]["tiles_majority"] for r in
               read_json(Path(plan["tiles_result"]))["records"]}
    rows=load_cases(read_json(Path(plan["confirmation"])))
    records,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            key=(row["object_id"],row["guide"])
            witness=cached[key]
            if sha256(witness["mask_cache"])!=witness["mask_cache_sha256"]:
                raise ValueError("Frozen SAM cache changed")
            area=bounding_crop(guide)
            with np.load(witness["mask_cache"],allow_pickle=False) as package:
                shape=tuple(package["shape"])
                if tuple(package["area"])!=(area[0].start,area[0].stop,area[1].start,area[1].stop):
                    raise ValueError("Frozen crop changed")
                forward=np.unpackbits(package["sam_tiles_majority"],count=np.prod(shape)).reshape(shape).astype(bool)
            active,geometry=broad(guide)
            masks,decision=candidates(predictor,rgb[area],guide[area],forward,active,budget)
            reference=reference_features(truth,guide)
            initial=quality(guide,truth)
            measures={}
            for name,mask in masks.items():
                full=guide.copy()
                full[area]=mask
                counts=quality(full,truth)
                if name=="forward" and any(witnesses[key][k]!=v for k,v in counts.items()):
                    raise ValueError("Frozen forward counts changed")
                measures[name]={**counts,"reduction":improvement(initial,counts),
                                "detail":boundary_scores(full,reference)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "category":row["category"],"geometry":geometry,"decision":decision,
                            "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                            "baseline":initial,"variants":measures})
            print(f"{len(records)}/{len(rows)} {active}",flush=True)
        del rgb,truth,guide,reference,full,masks
        case=plan["diagnostic"]
        dims=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*dims,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=dims)
        area=bounding_crop(guide)
        shape=predict(predictor,rgb[area],guide[area])
        if shape is None:
            raise ValueError("Missing diagnostic forward mask")
        forward=fuse(rgb[area],shape,predictor,budget)[0]["tiles_majority"]
        active,geometry=broad(guide)
        masks,decision=candidates(predictor,rgb[area],guide[area],forward,active,budget)
        vx,vy,_,_=case["view"]
        lx,ly,rx,ry=plan["arm_focus_xyxy"]
        dy,dx=area[0].start,area[1].start
        focus=np.s_[vy+ly-dy:vy+ry-dy,vx+lx-dx:vx+rx-dx]
        with Image.open(plan["draft"]) as image:
            target=np.asarray(image)[ly:ry,lx:rx]
        former=guide[area][focus]
        missed=(target==255)&~former
        arm={name:{"missing_recovered":int((mask[focus]&missed).sum()),
                   "background_added":int((mask[focus]&~former&(target==0)).sum())}
             for name,mask in masks.items()}
    summary={}
    for name in records[0]["variants"]:
        variants=[r["variants"][name] for r in records]
        scores=[v["reduction"] for v in variants if v["reduction"] is not None]
        fine=[v["detail"]["thin_retained"]/v["detail"]["thin_total"] for v in variants if v["detail"]["thin_total"]]
        summary[name]={"median_reduction":median(scores),"gestures_at_85":sum(v>=.85 for v in scores),
                       "regressions":sum(v<0 for v in scores),"thin_retained_median":median(fine)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"geometry":geometry,"decision":decision,"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
