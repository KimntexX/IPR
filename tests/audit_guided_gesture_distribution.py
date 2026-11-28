"""Audit the training gesture distribution before changing the simulator."""
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster
from study_guided_native_sam_refiner import pool


def stats(guide, truth):
    subject=truth==255
    background=truth==0
    if guide.shape!=truth.shape or not subject.any():
        raise ValueError("Reference geometry or foreground is invalid")
    missing=subject&~guide
    added=background&guide
    intersection=int((subject&guide).sum())
    sampled_subject=int(subject.sum())
    far=missing&~dilate(guide,24)
    outside=added&~dilate(subject,24)
    return {"subject_pixels":sampled_subject,"guide_pixels":int(guide.sum()),
            "unknown_pixels":int((truth==128).sum()),"missing":int(missing.sum()),"added":int(added.sum()),
            "far_missing":int(far.sum()),"far_added":int(outside.sum()),
            "initial_iou":intersection/max(1,int((added|subject).sum()))}


def run():
    raw=Path("docs/validation/raw")
    path=raw/"b5-guided-native-sam-refiner-plan-v001-20261126T184652Z.json"
    plan=read_json(path)
    for field in ("confirmation","historical","manual_train","assistant_train","synthetic_train","reserve_catalog"):
        ref=plan[field]
        if sha256(ref)!=plan["hashes"][ref]:
            raise ValueError(f"Frozen {field} changed")
    development={"recent":load_cases(read_json(Path(plan["confirmation"]))),
                 "historical":read_json(Path(plan["historical"]))["records"]}
    synthetic,actual=pool(plan,development)
    sources={"train_synthetic":synthetic,**development}
    assistant_ids={r["object_id"] for r in read_json(Path(plan["assistant_train"]))["records"]}
    sources["train_assistant"]=[r for r in actual if r["object_id"] in assistant_ids]
    sources["train_human"]=[r for r in actual if r["object_id"] not in assistant_ids]
    if not all(sources.values()):
        raise ValueError("Source groups incomplete")
    records=[]
    groups=defaultdict(list)
    start=monotonic()
    for label,rows in sources.items():
        for row in rows:
            if psutil.virtual_memory().percent>=92 or monotonic()-start>600:
                raise RuntimeError("Distribution audit exceeded the resource budget")
            if sha256(row["truth"])!=row["truth_sha256"]:
                raise ValueError("Reference changed")
            with Image.open(row["truth"]) as source:
                truth=np.asarray(source)
            guide=raster(row)
            values=stats(guide,truth)
            result={"source":label,"gesture":row["guide"],"origin":row["origin"],
                    "capture":row["capture_id"],"leakage_group":row["leakage_group"],
                    "reference_sha256":row["truth_sha256"],"source_sha256":row["source_sha256"],
                    "positive_entries":sum(e["label"]==255 and e["kind"]!="click" for e in row["entries"]),
                    "negative_entries":sum(e["label"]==0 and e["kind"]!="click" for e in row["entries"]),
                    **values}
            records.append(result)
            groups[label,row["guide"]].append(result)
        print(label,len(rows),flush=True)
    summary={}
    for (label,kind),rows in groups.items():
        def quantile(metric):
            return np.quantile([metric(r) for r in rows],[.1,.5,.9]).tolist()
        summary.setdefault(label,{})[kind]={"count":len(rows),"independent_captures":len({r["capture"] for r in rows}),
                      "iou":quantile(lambda r:r["initial_iou"]),
                      **{k:quantile(lambda r:r[k]/r["subject_pixels"]) for k in ("missing","added","far_missing","far_added")},
                      "positive_entries":quantile(lambda r:r["positive_entries"]),
                      "negative_gesture_count":sum(r["negative_entries"]>0 for r in rows)}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-gesture-distribution-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"plan_sha256":sha256(path),
                       "script_sha256":sha256(__file__),"far_distance_px":24,"area_normalization":"certain foreground",
                       "quantiles":[.1,.5,.9],"independent_predictions":0,"records":records,"summary":summary,
                       "seconds":monotonic()-start})
    print(output,flush=True)


if __name__=="__main__":
    run()
