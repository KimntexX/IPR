"""Test the frozen photometric gate on further reviewed IPR development scenes."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import read_object
from study_guided_dense_refiner import load_guide
from study_guided_inverse_prompt import broad
from study_guided_native_sam_refiner import pool
from study_guided_occlusion_brackets import metrics
from study_guided_optical_spatial_gate import consistency
from study_guided_optical_surface import propose
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality


def run():
    raw=Path("docs/validation/raw")
    path=raw/"b5-guided-dense-refiner-plan-v001-20261127T105559Z.json"
    gate_path=raw/"b5-guided-optical-spatial-gate-v001-20261127T111724Z.json"
    optical_path=raw/"b5-guided-optical-surface-v001-20261127T111525Z.json"
    plan=read_json(path)
    gate_proof=read_json(gate_path)
    optics=read_json(optical_path)
    if sha256("tests/study_guided_optical_spatial_gate.py")!=gate_proof["script_sha256"]:
        raise ValueError("Frozen optical gate code differs")
    if sha256("tests/study_guided_optical_surface.py")!=optics["script_sha256"]:
        raise ValueError("Frozen optical proposal differs")
    for key in ("manual_train","assistant_train","synthetic_train","confirmation","historical","reserve_catalog"):
        ref=plan[key]
        key_hash=ref.replace(chr(92),"/")
        if sha256(ref)!=plan["hashes"][key_hash if key_hash in plan["hashes"] else ref]:
            raise ValueError(f"Source {key} changed")
    dev={"current":load_cases(read_json(Path(plan["confirmation"]))),
         "historical":read_json(Path(plan["historical"]))["records"]}
    synthetic,actual=pool(plan,dev)
    assistant={(r["object_id"],r["guide"]) for r in read_json(Path(plan["assistant_train"]))["records"]}
    cohorts={"synthetic":synthetic,
             "assistant":[r for r in actual if (r["object_id"],r["guide"]) in assistant],
             "human":[r for r in actual if (r["object_id"],r["guide"]) not in assistant]}
    process,start=psutil.Process(),monotonic()
    report={}
    for group,rows in cohorts.items():
        cases=report[group]=[]
        for row in rows:
            if psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or monotonic()-start>600:
                raise RuntimeError("Cross-check exceeded budget")
            guide=load_guide(row)
            _,shape=broad(guide)
            record={"image":Path(row["image"]).name,"object_id":row["object_id"],"capture_id":row["capture_id"],
                    "source_sha256":row["source_sha256"],"truth_sha256":row["truth_sha256"],
                    "kind":row["guide"],"origin":row["origin"],"geometry":shape,"route":"geometry"}
            if .25<=shape["fraction"]<=.93 and shape["substantial_frame_edges"]>=1:
                rgb,truth=read_object([row])
                before=quality(guide,truth)
                candidate,g=propose(rgb,guide)
                record.update(before=before,gate=g,route=g.get("reason","photometry"))
                if g["applied"]:
                    result=consistency(rgb,guide,g)
                    allowed=result["valid"] and result["fraction"]>=gate_proof["minimum_overall_compatibility"] and result["cell_p10"]>=gate_proof["minimum_cell_p10"]
                    record.update(cross_validation=result,route="accepted" if allowed else "spatial_rejection",
                                  proposal=metrics(candidate["lit_adapted_add_only"],truth,before,reference_features(truth,guide)))
                    print(group,record["image"],row["guide"],record["route"],record["proposal"]["reduction"],flush=True)
                del rgb,truth,candidate
            cases.append(record)
        print(group,len(cases),flush=True)
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    p=raw/f"b5-guided-optical-gate-transfer-v001-{stamp}.json"
    write_json(p,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                  "source_plan_sha256":sha256(path),"fixed_gate_sha256":sha256(gate_path),
                  "source_proposal_sha256":sha256(optical_path),"distribution":"Previously prepared training material, separate from the gate-development cohorts",
                  "records":report,"independent_reserve_opened":False,"seconds":monotonic()-start})
    print(p,flush=True)


if __name__=="__main__":
    run()
