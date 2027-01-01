"""Measure the exact pixel-error ceiling of correction bands around cached SAM masks."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster
from study_guided_native_score_calibration import masks_from_cache
from study_guided_occlusion_brackets import summarize
from study_guided_sam_mask import improvement,quality

RADII=(32,64,128,256,512)


def audit(seed,truth,initial):
    output={}
    missing=(truth==255)&~seed
    spill=(truth==0)&seed
    for radius in RADII:
        # Subject omissions are reachable from foreground. Spills are reachable from background.
        final={"missing":int((missing&~dilate(seed,radius)).sum()),
               "false_added":int((spill&~dilate(~seed,radius)).sum())}
        output[str(radius)]={**final,"reduction":improvement(initial,final)}
    return output


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    cache_path=raw/"b5-guided-orientation-consistency-result-v001-20261126T183923Z.json"
    result_path=raw/"b5-guided-sam-weak-native-result-v001-20261126T132332Z.json"
    plan,cache,witness=map(read_json,(plan_path,cache_path,result_path))
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    records={}
    process,start=psutil.Process(),monotonic()
    def guard():
        if psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or monotonic()-start>600:
            raise RuntimeError("Ceiling audit exceeded resource budget")
    for name,rows in groups.items():
        results=records[name]=[]
        for row,old,ref in zip(rows,cache["records"][name],witness["records"][name],strict=True):
            guard()
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(ref["truth_sha256"],ref["gesture_sha256"]):
                raise ValueError("Frozen case changed")
            if sha256(row["truth"])!=row["truth_sha256"]:
                raise ValueError("Reference fingerprint changed")
            with Image.open(row["truth"]) as image:
                truth=np.asarray(image)
            guide=raster(row)
            masks=masks_from_cache(old,guide.shape)
            seed=masks["weak_single"]
            initial=quality(guide,truth)
            if initial!=ref["before"] or quality(seed,truth)!={k:ref["variants"]["weak_single"][k] for k in initial}:
                raise ValueError("Frozen counts differ")
            results.append({**{k:ref[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                            "before":initial,"seed":quality(seed,truth),"variants":audit(seed,truth,initial)})
        print(name,len(results),flush=True)
    arm_path=max(Path("build-patch_detection").glob("independent-qualification-preflight-*.json"))
    arm=read_json(arm_path)["arm_diagnostic"]
    for path in (arm["guide"],arm["reference"]):
        if sha256(path)!=plan["hashes"][path]:
            raise ValueError("Provisional arm inputs changed")
    left,top,right,bottom=arm["candidate_crop_xyxy"]
    src_x0,src_y0,src_x1,src_y1=arm["reference_roi_xyxy"]
    view_x,view_y,*_=arm["reference_view_xyxy"]
    w,h=arm["native_size"]
    guide=np.memmap(arm["guide"],dtype=np.bool_,mode="r",shape=(h,w))[top:bottom,left:right]
    roi=np.s_[src_y0-top:src_y1-top,src_x0-left:src_x1-left]
    truth=np.full(guide.shape,128,np.uint8)
    with Image.open(arm["reference"]) as image:
        truth[roi]=np.asarray(image)[src_y0-view_y:src_y1-view_y,src_x0-view_x:src_x1-view_x]
    initial=quality(guide,truth)
    seed=masks_from_cache(cache["arm_9539"],guide.shape)["weak_single"]
    if quality(seed,truth)!={k:witness["arm_9539"]["variants"]["weak_single"][k] for k in initial}:
        raise ValueError("Arm mask differs from frozen witness")
    arm_result={"before":initial,"seed":quality(seed,truth),"variants":audit(seed,truth,initial)}
    summary={name:summarize(rows,tuple(str(r) for r in RADII)) for name,rows in records.items()}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-native-band-ceiling-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                       "cache_sha256":sha256(cache_path),"witness_sha256":sha256(result_path),
                       "arm_plan_sha256":sha256(arm_path),"starts_from":"SAM Large weak mask",
                       "oracle":"All certain errors reachable in Chebyshev radius corrected perfectly.",
                       "qualification_result":False,"independent_lot_opened":False,"records":records,
                       "summary":summary,"arm_9539":arm_result,"seconds":monotonic()-start})
    print(output,summary,arm_result,flush=True)


if __name__=="__main__":
    run()
