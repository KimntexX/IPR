"""Check the fixed exterior gate on other reviewed landscape masks."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster,read_object
from study_guided_exterior_silhouette import propose
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_mask import quality


def run(plan_path,output):
    plan=read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path,value in plan["hashes"].items():
        if sha256(path)!=value:
            raise ValueError(f"Frozen input changed: {path}")
    existing=load_cases(read_json(Path(plan["confirmation"])))+read_json(Path(plan["historical"]))["records"]
    reserve=read_json(Path(plan["reserve"]))["cases"]
    excluded={row["leakage_group"] for row in existing+reserve}
    used_sources={r["source_sha256"] for r in existing}
    used_captures={r["capture_id"] for r in existing+reserve}
    prospects=[]
    for mode,path in plan["sources"].items():
        for row in read_json(Path(path))["records"]:
            if row["category"] not in plan["classes"]:
                continue
            if row["leakage_group"] in excluded or row["source_sha256"] in used_sources or row["capture_id"] in used_captures:
                continue
            reference=read_json(Path(row["truth"]).with_name("annotation.json"))
            if reference.get("human_verified") and reference.get("status")=="reviewed" and reference["truth_sha256"]==row["truth_sha256"]:
                prospects.append((mode,row))
    if not prospects:
        raise ValueError("No extra verified landscape gestures")
    started,process=monotonic(),psutil.Process()
    result={}
    for mode,row in prospects:
        if monotonic()-started>240 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
            raise RuntimeError("Exterior extension exceeded resource budget")
        rgb,truth=read_object([row])
        seed=raster(row)
        before=quality(seed,truth)
        candidate,gate=propose(rgb,seed,plan["minimum_ratio"])
        variants={key:metrics(value,truth,before) for key,value in candidate.items()}
        entry={k:row[k] for k in ("object_id","guide","origin","category","capture_id","source_sha256","truth_sha256")}
        entry.update({"image":Path(row["image"]).name,"gate":gate,"before":before,"variants":variants})
        result.setdefault(mode,[]).append(entry)
        print(entry["image"],entry["guide"],mode,gate.get("reason","applied"),flush=True)
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":result,
                       "summary":{k:summarize(rows,tuple(rows[0]["variants"])) for k,rows in result.items()},
                       "extra_development_only":True,"reserved_test_opened":False})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    argv=parser.parse_args()
    run(argv.plan,argv.output)
