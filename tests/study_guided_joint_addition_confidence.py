"""Measure SAM confidence on uncertain additions supplied by the joint paint prompt."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import argparse
import numpy as np
from PIL import Image
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster,read_object
from study_guided_ipr_paint_joint_prompt import points_for
from study_guided_sam_mask import improvement,prompts,quality
from study_guided_sam_weak_native import weak_prompt

THRESHOLDS=(0,2,4,6,8)


def joint_logits(predictor, rgb, guide, entries):
    height,width=guide.shape
    image, coarse, box = prompts(rgb,guide)
    left,top,right,bottom = box
    scale=np.array([(right-left-1)/max(width-1,1),(bottom-top-1)/max(height-1,1)],np.float32)
    origin=np.array([left,top],dtype=np.float32)
    positive=points_for(entries,guide,255,4)
    negative=points_for(entries,guide,0,2)
    if len(positive)==0:
        raise ValueError("No surviving positive paint point")
    coords=np.concatenate((positive,negative))*scale+origin
    labels=np.concatenate((np.ones(len(positive),dtype=np.int32),np.zeros(len(negative),dtype=np.int32)))
    predictor.set_image(image)
    try:
        logits,scores,_=predictor.predict(mask_input=coarse*.25,point_coords=coords,point_labels=labels,
                                           multimask_output=False,return_logits=True)
        if not np.isfinite(logits).all() or not np.isfinite(scores).all():
            raise ValueError("Nonfinite score from SAM")
        return np.asarray(Image.fromarray(logits[0]).crop(box).resize((width,height),Image.Resampling.BILINEAR))
    finally:
        predictor.reset_predictor()


def support(seed, logits, truth, thresholds=THRESHOLDS):
    before=quality(seed,truth)
    available=~seed
    out={"seed":before}
    bins=[]
    previous=None
    for level in thresholds:
        eligible=available & (logits>level)
        counts={"foreground":int((eligible&(truth==255)).sum()),
                "background":int((eligible&(truth==0)).sum()),
                "uncertain":int((eligible&(truth==128)).sum())}
        if previous is not None:
            bins.append({"upper_logit":level,**{k:previous[k]-counts[k] for k in counts}})
        out[f"logit_gt_{level}"]={"missing":before["missing"]-counts["foreground"],
                                 "false_added":before["false_added"]+counts["background"]}
        previous=counts
    bins.append({"upper_logit":None,**previous})
    return before,bins,out


def run(thresholds, revision):
    root=Path("docs/validation/raw")
    base=root/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    prior=root/"b5-guided-ipr-paint-joint-point-mask-v001-20261126T193217Z.json"
    plan=read_json(base)
    last=read_json(prior)
    for file in (plan["large_weights"],plan["confirmation"],plan["historical"]):
        if sha256(file)!=plan["hashes"][file]:
            raise ValueError("Frozen input changed")
    if sha256("tests/study_guided_ipr_paint_joint_prompt.py")!=last["script_sha256"]:
        raise ValueError("Joint prompt changed")
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    process,start=psutil.Process(),monotonic()

    def guard():
        if monotonic()-start>900 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise RuntimeError("SAM confidence study exceeded time or RAM budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device="cuda",apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    records,summary={},{}
    with torch.inference_mode():
        for group,data in groups.items():
            witnesses={r["object_id"]:r for r in last["records"][group]}
            rows=records[group]=[]
            for row in data:
                if row["guide"]!="paint":
                    continue
                guard()
                known=witnesses[row["object_id"]]
                rgb,truth=read_object([row])
                guide=raster(row)
                seed=weak_prompt(predictor,rgb,guide)
                logits=joint_logits(predictor,rgb,guide,row["entries"])
                before,bins,variants=support(seed,logits,truth,thresholds)
                if before!={k:known["weak_single"][k] for k in before} or quality(logits>0,truth)!=known["weak_points_eraser"]["result"]:
                    raise ValueError("Witness mask error counts changed")
                variants["guarded_mask_prompt"]={k:known["guarded_mask_prompt"][k] for k in before}
                rows.append({"image":known["image"],"object_id":known["object_id"],
                             "truth_sha256":known["truth_sha256"],"gesture_sha256":known["gesture_sha256"],
                             "initial":known["initial"],"addition_logit_bins":bins,"errors":variants})
                print(group,known["image"],[(b["foreground"],b["background"]) for b in bins],flush=True)
                del rgb,truth,seed,guide,logits
            initial=sum(sum(r["initial"].values()) for r in rows)
            summary[group]={}
            for name in rows[0]["errors"]:
                totals={k:sum(r["errors"][name][k] for r in rows) for k in ("missing","false_added")}
                values=[improvement(r["initial"],r["errors"][name]) for r in rows]
                summary[group][name]={**totals,"pooled":1-sum(totals.values())/initial,
                                      "at_85":sum(v is not None and v>=.85 for v in values),
                                      "regressions":sum(v is not None and v<0 for v in values)}
            end=sum(min(sum(v.values()) for v in r["errors"].values()) for r in rows)
            summary[group]["oracle_per_image_pooled"]=1-end/initial
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=root/f"b5-guided-joint-addition-confidence-v{revision:03d}-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"prior_sha256":sha256(prior),
                       "script_sha256":sha256(__file__),"fixed_logit_thresholds":list(thresholds),"metric":"raw SAM logits",
                       "reference_used_in_prediction":False,"independent_lot_opened":False,
                       "summary":summary,"records":records,"seconds":monotonic()-start})
    print(output,summary,flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fine",action="store_true")
    args=parser.parse_args()
    thresholds = (0,.125,.25,.5,.75,1,1.5,2) if args.fine else THRESHOLDS
    run(thresholds, 2 if args.fine else 1)
