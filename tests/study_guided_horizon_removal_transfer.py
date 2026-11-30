"""Evaluate removal beyond a detected horizon on IPR development material."""
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import read_object
from study_guided_dense_refiner import load_guide
from study_guided_native_sam_refiner import pool
from study_guided_occlusion_brackets import metrics
from study_guided_optical_horizon_cap import horizon
from study_guided_optical_surface import propose
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality


def apply_cap(mask,line):
    if line.shape!=(mask.shape[1],):
        raise ValueError("Horizon geometry does not match input")
    return mask & (np.arange(mask.shape[0])[:,None]<line[None,:])


def run():
    raw=Path("docs/validation/raw")
    source=raw/"b5-guided-dense-refiner-plan-v001-20261127T105559Z.json"
    local_gate=raw/"b5-guided-optical-spatial-gate-v001-20261127T111724Z.json"
    transfer_gate=raw/"b5-guided-optical-gate-transfer-v001-20261127T112020Z.json"
    prior=raw/"b5-guided-optical-horizon-cap-v001-20261127T112311Z.json"
    plan,g1,g2,witness=map(read_json,(source,local_gate,transfer_gate,prior))
    if sha256("tests/study_guided_optical_horizon_cap.py")!=witness["script_sha256"]:
        raise ValueError("Horizon source changed")
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    simulated,drawn=pool(plan,cohorts)
    assistant={(r["object_id"],r["guide"]) for r in read_json(Path(plan["assistant_train"]))["records"]}
    cohorts.update(synthetic=simulated,
                   human=[r for r in drawn if (r["object_id"],r["guide"]) not in assistant],
                   assistant=[r for r in drawn if (r["object_id"],r["guide"]) in assistant])
    optical={}
    for group,rows in g2["records"].items():
        for row in rows:
            if row["route"]=="accepted":
                key=(group,row["source_sha256"],row["truth_sha256"],row["kind"])
                optical[key]=row["proposal"]
    for group,records in g1["records"].items():
        for row,record in zip(cohorts[group],records,strict=True):
            cv=record["cross_validation"]
            if cv["valid"] and cv["fraction"]>=.8 and cv["cell_p10"]>=.6:
                key=(group,row["source_sha256"],row["truth_sha256"],row["guide"])
                optical[key]=record["variants"]["spatial"]
    start,process=monotonic(),psutil.Process()
    records={}
    for group,rows in cohorts.items():
        entries=records[group]=[]
        for row in rows:
            if monotonic()-start>600 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
                raise RuntimeError("Horizon transfer exceeded resource budget")
            guide=load_guide(row)
            fraction=float(guide[:max(1,round(guide.shape[0]*.01))].any(axis=0).mean())
            record={"image":Path(row["image"]).name,"capture":row["capture_id"],"guide":row["guide"],
                    "truth_sha256":row["truth_sha256"],"source_sha256":row["source_sha256"],
                    "origin":row["origin"],"top_coverage":fraction,"state":"insufficient_header_support"}
            if fraction>=.65:
                rgb,truth=read_object([row])
                line,info=horizon(rgb,guide)
                record.update(state=info["reason"],horizon=info)
                if line is not None:
                    initial=quality(guide,truth)
                    features=reference_features(truth,guide)
                    masks={"trim":apply_cap(guide,line)}
                    key=(group,row["source_sha256"],row["truth_sha256"],row["guide"])
                    if key in optical:
                        proposal=propose(rgb,guide)[0]["lit_adapted_add_only"]
                        if quality(proposal,truth)!={k:optical[key][k] for k in initial}:
                            raise ValueError("Optical witness differs")
                        masks["trim_and_add"]=apply_cap(proposal,line)
                    record.update(before=initial,variants={k:metrics(m,truth,initial,features) for k,m in masks.items()})
                    print(group,record["image"],row["guide"],
                          {k:round(v["reduction"],4) for k,v in record["variants"].items()},flush=True)
                    del masks,features
                    if key in optical:
                        del proposal
                del rgb,truth
            entries.append(record)
        print(group,len(entries),Counter(r["state"] for r in entries),flush=True)
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-horizon-removal-transfer-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),"prior_sha256":sha256(prior),
                       "dense_plan_sha256":sha256(source),"gate_sha256":[sha256(local_gate),sha256(transfer_gate)],
                       "rule":"Remove pixels below the frozen horizon; also combine accepted photometric extension when available.",
                       "records":records,"summary":{k:dict(Counter(r["state"] for r in v)) for k,v in records.items()},
                       "independent_lot_opened":False,"seconds":monotonic()-start})
    print(output,flush=True)


if __name__=="__main__":
    run()
