"""Measure distance-limited additions supplied by the joint paint prompt."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_ipr_paint_joint_prompt import predict
from study_guided_sam_mask import improvement,quality
from study_guided_sam_weak_native import weak_prompt

RADII=(32,128,512,2048)


def support(guide,seed,proposal,truth):
    before=quality(seed,truth)
    add=proposal & ~seed
    out={"seed":before}
    bins=[]
    previous={"foreground":0,"background":0,"uncertain":0}
    for radius in (*RADII,None):
        eligible=add if radius is None else add & dilate(guide,radius)
        counts={"foreground":int((eligible&(truth==255)).sum()),
                "background":int((eligible&(truth==0)).sum()),
                "uncertain":int((eligible&(truth==128)).sum())}
        bins.append({"limit_px":radius,**{k:counts[k]-previous[k] for k in counts}})
        label="unbounded" if radius is None else f"within_{radius}"
        out[label]={"missing":before["missing"]-counts["foreground"],
                    "false_added":before["false_added"]+counts["background"]}
        previous=counts
    return before,bins,out


def run():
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
            raise RuntimeError("Distance study exceeded time or RAM budget")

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
                proposals,_,_=predict(predictor,rgb,guide,row["entries"])
                proposal=proposals["weak_points_eraser"]
                before,bins,variants=support(guide,seed,proposal,truth)
                if before!={k:known["weak_single"][k] for k in before} or quality(proposal,truth)!=known["weak_points_eraser"]["result"]:
                    raise ValueError("Witness mask error counts changed")
                variants["guarded_mask_prompt"]={k:known["guarded_mask_prompt"][k] for k in before}
                rows.append({"image":known["image"],"object_id":known["object_id"],
                             "truth_sha256":known["truth_sha256"],"gesture_sha256":known["gesture_sha256"],
                             "initial":known["initial"],"addition_distance_bins":bins,"errors":variants})
                print(group,known["image"],[(b["foreground"],b["background"]) for b in bins],flush=True)
                del rgb,truth,seed,guide,proposal,proposals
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
    output=root/f"b5-guided-joint-addition-distance-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"prior_sha256":sha256(prior),
                       "script_sha256":sha256(__file__),"fixed_radii_px":list(RADII),"metric":"Chebyshev",
                       "reference_used_in_prediction":False,"independent_lot_opened":False,
                       "summary":summary,"records":records,"seconds":monotonic()-start})
    print(output,summary,flush=True)


if __name__=="__main__":
    run()
