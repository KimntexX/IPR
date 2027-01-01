"""Test SAM on shadow-lifted views generated from native RAW working pixels."""
from datetime import datetime,timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from analysis.render import RenderServer
from click_segmentation import sha256,write_json
from evaluate_guided_cutout_independent import bracketed_boundary_scores
from guided_completion_photometry import LUMA,encode_view,rec2020_to_linear_srgb
from prepare_guided_cutout import read_json
from study_guided_arm_pairwise_proposals import replay
from study_guided_occlusion_brackets import metrics
from study_guided_sam_mask import quality


def lift(raw, strength):
    if strength<=0:
        raise ValueError("Expected positive lift strength")
    luma=np.maximum(raw@LUMA,1e-7)
    gain=np.log1p(strength*luma)/(luma*np.log1p(strength))
    return encode_view(raw*gain[:,:,None],"neutral")


def fade_window(base,toned,width=96):
    h,w=base.shape[:2]
    if toned.shape!=base.shape or width<=0:
        raise ValueError("Tone view geometry mismatch")
    y=np.minimum(np.arange(h),np.arange(h)[::-1])
    x=np.minimum(np.arange(w),np.arange(w)[::-1])
    alpha=np.minimum(1,np.minimum(y[:,None],x[None,:])/width).astype(np.float32)[:,:,None]
    return np.rint(base*(1-alpha)+toned*alpha).astype(np.uint8)


def run():
    docs=Path("docs/validation/raw")
    p=docs/"b5-guided-cutout-completion-photometry-plan-v001-20261125T125340Z.json"
    source=read_json(p)
    prior=docs/"b5-guided-sam-multi-proposal-result-v001-20261126T123218Z.json"
    baseline=read_json(prior)["arm_9539"]
    arm_plan=max(Path("build-patch_detection").glob("independent-qualification-preflight-*.json"))
    config=read_json(arm_plan)
    spec=config["arm_diagnostic"]
    fingerprints={Path(f).resolve():d for f,d in config["hashes"].items()}
    for f in (spec["rgb"],spec["guide"],spec["reference"],config["large_weights"]):
        if sha256(f)!=fingerprints[Path(f).resolve()]:
            raise ValueError("Frozen arm input changed")
    for f in (source["render_server"],source["raw"],source["dcp"]):
        if sha256(f)!=source["hashes"][f]:
            raise ValueError("Frozen render input changed")
    vx,vy,vx1,vy1=spec["reference_view_xyxy"]
    x0,y0,x1,y1=spec["reference_roi_xyxy"]
    l,t,r,b=spec["candidate_crop_xyxy"]
    w,h=spec["native_size"]
    image=np.memmap(spec["rgb"],np.uint8,"r",shape=(h,w,3))[t:b,l:r]
    guide=np.memmap(spec["guide"],np.bool_,"r",shape=(h,w))[t:b,l:r]
    focus=np.s_[y0-t:y1-t,x0-l:x1-l]
    tonal=np.s_[vy-t:vy1-t,vx-l:vx1-l]
    with Image.open(spec["reference"]) as truth:
        labels=np.asarray(truth)[y0-vy:y1-vy,x0-vx:x1-vx]
    start,process=monotonic(),psutil.Process()
    def guard():
        if monotonic()-start>350 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise RuntimeError("RAW tone comparison exceeded resource budget")
    guard()
    with RenderServer(source["render_server"]) as render:
        raw,header=render.working_rgb(source["raw"],[vx,vy,vx1-vx,vy1-vy],lens_correction=True,profile=source["dcp"])
    linear=rec2020_to_linear_srgb(raw)
    if not np.isfinite(linear).all() or (header["source_width"],header["source_height"])!=(w,h):
        raise ValueError("Source geometry or linear samples differ")
    exposure={"raw_shadow_8":lift(linear,8),"raw_shadow_64":lift(linear,64)}
    witness={v["id"]:v for v in baseline["proposals"]}
    before=quality(guide[focus],labels)
    controls,records={},{}
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",config["large_weights"],device="cuda",apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    with torch.inference_mode():
        for name in ("original",*exposure):
            guard()
            if name=="original":
                trial=image
            else:
                trial=np.array(image)
                trial[tonal]=fade_window(image[tonal],exposure[name])
            masks=replay(predictor,trial,guide,focus,guard)
            variants={"family":{k:metrics(v,labels,before) for k,v in masks.items()}}
            if name=="original":
                for k,v in variants["family"].items():
                    if quality(masks[k],labels)!={key:witness[k][key] for key in before}:
                        raise ValueError("Frozen neutral witness did not reproduce")
                controls=masks
            else:
                for k in ("official_0","weak_mask_0"):
                    safe=controls[k]&masks[k]
                    variants[f"{k}_supported_removal"]=metrics(safe,labels,before)
                    variants[f"{k}_supported_removal"]["brackets"]=bracketed_boundary_scores(safe,labels,max_gap=24)
            records[name]=variants
            print(name,max((v["reduction"],k) for k,v in variants["family"].items()),flush=True)
            del trial
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=docs/f"b5-guided-sam-arm-raw-lift-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                       "export_plan_sha256":sha256(p),"arm_plan_sha256":sha256(arm_plan),
                       "neutral_witness_sha256":sha256(prior),"declaration":header["declaration"],
                       "luma_gain":"log1p(k * Y) / (Y * log1p(k)); preserves linear RGB ratios before clipping",
                       "tonal_rect_xywh":[vx,vy,vx1-vx,vy1-vy],"feather_px":96,"k_values":[8,64],
                       "provisional_reference":True,"before":before,"variants":records,
                       "reserved_test_opened":False,"seconds":monotonic()-start})
    print(output,flush=True)


if __name__=="__main__":
    run()
