"""Assess one fixed segmentation recipe on an earlier, separate development cohort."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch

from click_segmentation import sha256, write_json
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_inverse_prompt import broad
from study_guided_sam_adapter_tiles import preserve_structure
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_local_reset import merge
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_prompt_adapter import GestureAdapter
from study_guided_sam_tiles import fuse, predict


def run(plan_path,output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    archive=read_json(Path(plan["historical"]))
    proof=read_json(Path(plan["readiness"]))
    if proof["historical_result_sha256"]!=sha256(plan["historical"]):
        raise ValueError("Historical cohort differs from the readiness audit")
    accepted={(r["object_id"],r["guide"]):r for r in proof["records"]}
    rows=archive["records"]
    if len(rows)!=proof["verified_gestures"]:
        raise ValueError("Historical gesture count changed")
    candidate=plan["candidate"]
    if candidate not in {"official_dual","adapted_dual","adapted_guarded","adapted_tiled"}:
        raise ValueError("Select a single tested recipe before opening the historical cohort")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Historical evaluation exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Historical evaluation exceeded process budget")

    def load(letter,file):
        net=build_sam2(f"configs/sam2.1/sam2.1_hiera_{letter}.yaml",file,device="cuda",
                        apply_postprocessing=False).eval()
        return SAM2ImagePredictor(net,max_hole_area=0,max_sprinkle_area=0)

    large=load("l",plan["large_weights"])
    tiny=load("t",plan["tiny_weights"]) if candidate!="adapted_tiled" else None
    if candidate.startswith("adapted"):
        adapter=GestureAdapter().to("cuda").eval()
        adapter.load_state_dict(torch.load(plan["checkpoint"],map_location="cpu",weights_only=True),strict=True)
    records,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            key=(row["object_id"],row["guide"])
            witness=accepted[key]
            if any(row[key]!=witness[key] for key in ("source_sha256","truth_sha256","gesture_mask_sha256",
                                                     "capture_id","leakage_group")):
                raise ValueError("Historical case changed after audit")
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            area=bounding_crop(guide)
            source,gesture=rgb[area],guide[area]
            original=predict(large,source,gesture)
            if original is None:
                raise ValueError("Missing Large proposal")
            baseline=fuse(source,original,large,budget)[0]["tiles_majority"]
            result=baseline
            if candidate.startswith("adapted"):
                handle=large.model.sam_prompt_encoder.mask_downscaling.register_forward_pre_hook(
                    lambda _encoder,args:(adapter(args[0]),))
                try:
                    whole=predict(large,source,gesture)
                finally:
                    handle.remove()
                if whole is None:
                    raise ValueError("Missing adapted proposal")
                result=fuse(source,whole,large,budget)[0]["tiles_majority"]
            if tiny is not None:
                support=predict(tiny,source,gesture)
                if support is None:
                    raise ValueError("Missing Tiny support")
                local=fuse(source,gesture,tiny,budget)[0]["tiles_majority"]
                result=merge(result,local,support,gesture,96)["dual_additions"]
            if candidate=="adapted_guarded":
                result=preserve_structure(result,gesture,broad(guide)[0])
            first=quality(guide,truth)
            features=reference_features(truth,guide)
            result_scores={}
            for name,mask in (("official_tiled",baseline),(candidate,result)):
                full=guide.copy()
                full[area]=mask
                errors=quality(full,truth)
                result_scores[name]={**errors,"reduction":improvement(first,errors),
                                     "detail":boundary_scores(full,features)}
            records.append({"image":Path(row["image"]).name,"object_id":last,"category":row["category"],
                            "guide":row["guide"],"leakage_group":row["leakage_group"],
                            "baseline":first,"variants":result_scores,"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"]})
            print(f"{len(records)}/{len(rows)}",flush=True)
    summary={}
    for name in ("official_tiled",candidate):
        values=[r["variants"][name] for r in records]
        reduction=[v["reduction"] for v in values if v["reduction"] is not None]
        details=[v["detail"]["thin_retained"]/v["detail"]["thin_total"] for v in values if v["detail"]["thin_total"]]
        denominator=sum(sum(r["baseline"].values()) for r in records)
        remaining=sum(v["missing"]+v["false_added"] for v in values)
        summary[name]={"median_reduction":median(reduction),"pooled_reduction":1-remaining/denominator,
                       "thin_median":median(details) if details else None,"regressions":sum(r<0 for r in reduction),
                       "gestures_at_85":sum(r>=.85 for r in reduction)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"candidate":candidate,"summary":summary,"records":records,
                       "historical_development_only":True,"blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
