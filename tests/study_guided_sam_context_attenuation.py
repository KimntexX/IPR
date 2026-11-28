"""Test whether attenuating distant texture improves a weak SAM mask prompt."""
import gc
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image, ImageFilter
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from evaluate_guided_cutout_independent import measure_arm
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import prompts,quality
from study_guided_sam_multi_proposal import prompt_variants

NAMES=("blur_distant","dim_distant","agreed_changes")


def distant_weight(marked, near=32, far=128):
    """Ramp in coarse-image pixels outside the painted or enclosed area."""
    if not 0 <= near < far:
        raise ValueError("Invalid ramp")
    alpha=np.ones(marked.shape,dtype=np.float32)
    for radius in range(far,near,-16):
        alpha[dilate(marked,radius)]=(radius-near)/(far-near)
    alpha[dilate(marked,near)]=0
    return alpha


def run_predictions(predictor,rgb,guide,guard):
    image,coarse,box=prompts(rgb,guide)
    _,prompt,points,labels,_=next(x for x in prompt_variants(coarse,box) if x[0]=="weak_mask")
    left,top,right,bottom=box
    stage=Image.new("L",(1024,1024))
    view=Image.fromarray(guide.astype(np.uint8)*255)
    stage.paste(view.resize((right-left,bottom-top),Image.Resampling.BOX),(left,top))
    alpha=distant_weight(np.asarray(stage)>127)
    blurred=np.asarray(Image.fromarray(image).filter(ImageFilter.GaussianBlur(radius=14)))
    def infer(photo):
        guard()
        predictor.set_image(photo)
        try:
            logits,scores,_=predictor.predict(mask_input=prompt,point_coords=points,point_labels=labels,
                                               multimask_output=False,return_logits=True)
            if not np.isfinite(logits).all() or not np.isfinite(scores).all():
                raise ValueError("Nonfinite SAM prediction")
            native=Image.fromarray(logits[0]).crop(box).resize(guide.shape[::-1],Image.Resampling.BILINEAR)
            return np.asarray(native)>0
        finally:
            predictor.reset_predictor()
    seed=infer(image)
    attenuate=(image*(1-alpha[:,:,None])+blurred*alpha[:,:,None]).round().astype(np.uint8)
    blur=infer(attenuate)
    attenuate=(image*(1-.55*alpha[:,:,None])).round().astype(np.uint8)
    dim=infer(attenuate)
    return {"seed":seed,"blur_distant":blur,"dim_distant":dim,"agreed_changes":np.where(blur==dim,blur,seed)}


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    witness_path=raw/"b5-guided-sam-weak-native-result-v001-20261126T132332Z.json"
    plan=read_json(plan_path)
    witnesses=read_json(witness_path)
    local=max(Path("build-patch_detection").glob("independent-qualification-preflight-*.json"))
    arm=read_json(local)
    for name in (plan["tiny_weights"],plan["confirmation"],plan["historical"],plan["draft"],plan["diagnostic"]["rgb"],plan["diagnostic"]["guide"]):
        if sha256(name)!=plan["hashes"][name]:
            raise ValueError("Frozen reference or checkpoint changed")
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    process,start=psutil.Process(),monotonic()
    def guard():
        system=psutil.virtual_memory().percent
        resident=process.memory_info().rss/1024**3
        gpu=torch.cuda.memory_allocated()/1024**3
        if monotonic()-start>900 or system>=92 or resident>4 or gpu>5:
            raise RuntimeError(f"Budget exceeded: system {system}%, process {resident:.2f} GiB, CUDA {gpu:.2f} GiB")
    torch.set_num_threads(4)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    model=build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",device="cpu",apply_postprocessing=False)
    checkpoint=torch.load(plan["tiny_weights"],map_location="cpu",weights_only=True,mmap=True)
    model.load_state_dict(checkpoint["model"],strict=True,assign=True)
    model.eval()
    del checkpoint
    gc.collect()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    records={}
    with torch.inference_mode():
        for group,data in groups.items():
            cases=records[group]=[]
            for row,known in zip(data,witnesses["records"][group],strict=True):
                guard()
                if (row["truth_sha256"],row["gesture_mask_sha256"])!=(known["truth_sha256"],known["gesture_sha256"]):
                    raise ValueError("Frozen reference or gesture differs")
                rgb,truth=read_object([row])
                guide=raster(row)
                masks=run_predictions(predictor,rgb,guide,guard)
                before=quality(guide,truth)
                features=reference_features(truth,guide)
                variants={name:metrics(mask,truth,before,features) for name,mask in masks.items()}
                if before!=known["before"]:
                    raise ValueError("Frozen initial error counts differ")
                variants["native_guarded"]=known["variants"]["native_guarded"]
                cases.append({**{k:known[k] for k in ("object_id","image","guide","truth_sha256","gesture_sha256")},
                              "before":before,"variants":variants})
                print(group,len(cases),flush=True)
                del rgb,truth,masks,guide,features
                gc.collect()
        diagnostic={}
        arm_masks={}
        def select(which,rgb,guide):
            if not arm_masks:
                arm_masks.update(run_predictions(predictor,rgb,guide,guard))
            return arm_masks[which]
        for name in ("seed",*NAMES):
            diagnostic[name]=measure_arm(arm,lambda rgb,guide:select(name,rgb,guide))
    summary={name:summarize(rows,tuple(rows[0]["variants"])) for name,rows in records.items()}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-sam-context-attenuation-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                       "witness_sha256":sha256(witness_path),"input_plan_sha256":sha256(plan_path),
                       "arm_plan_sha256":sha256(local),"fixed_ramp_px":[32,128],"blur_sigma_px":14,
                       "maximum_dimming":.55,"model":"SAM 2.1 Tiny","device":"cpu","cuda_attempts":"RAM guard stopped inference, no scores used","reserved_test_opened":False,"records":records,
                       "summary":summary,"arm_9539":diagnostic,"seconds":monotonic()-start})
    print(output,summary,{k:v["error_reduction"] for k,v in diagnostic.items()},flush=True)


if __name__=="__main__":
    run()
