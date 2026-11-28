"""Audit photometric completion with spatially withheld portions of the user's gesture."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_optical_surface import propose
from study_guided_photometric_occlusion import anchors,basis,iterate_fit,photometry
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality


def consistency(rgb,guide,limits):
    height,width=guide.shape
    margin=max(32,round(min(height,width)*.012))
    y,x=anchors(~dilate(~guide,margin))
    if len(x)<300:
        return {"valid":False,"reason":"too_few_core_pixels"}
    points=basis(2*x/max(width-1,1)-1,2*y/max(height-1,1)-1)
    values=photometry(rgb[y,x,None])[:,0]
    # Large checkerboard cells keep the held-out color observations spatially separated.
    xcell,ycell=x*8//width,y*8//height
    folds=(xcell+ycell)%2
    accepted=np.zeros(len(x),bool)
    for fold in (0,1):
        test=folds==fold
        if min(int(test.sum()),int((~test).sum()))<150:
            return {"valid":False,"reason":"missing_fold"}
        coefficients=iterate_fit(points[~test],values[~test])
        residual=values[test]-points[test]@coefficients
        accepted[test]=(residual[:,0]>=limits["lower_luma"]) & (
            np.linalg.norm(residual[:,1:],axis=1)<=limits["chromatic_limit"])
    samples=[]
    for cell in np.unique(ycell*8+xcell):
        selected=(ycell*8+xcell)==cell
        if selected.sum()>=30:
            samples.append({"cell":int(cell),"count":int(selected.sum()),
                            "compatible_fraction":float(accepted[selected].mean())})
    if len(samples)<4:
        return {"valid":False,"reason":"insufficient_spatial_support"}
    return {"valid":True,"fraction":float(accepted.mean()),
            "cell_p10":float(np.quantile([r["compatible_fraction"] for r in samples],.1)),
            "by_cell":samples}


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    prior_path=raw/"b5-guided-optical-surface-v001-20261127T111525Z.json"
    plan,prior=read_json(plan_path),read_json(prior_path)
    if sha256("tests/study_guided_optical_surface.py")!=prior["script_sha256"]:
        raise ValueError("Optical candidate differs from previous result")
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    start,process=monotonic(),psutil.Process()
    records={}
    for group,rows in groups.items():
        records[group]=[]
        for row,witness in zip(rows,prior["records"][group],strict=True):
            if monotonic()-start>600 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
                raise RuntimeError("Validation exceeded resource budget")
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                raise ValueError("Frozen case changed")
            before=witness["before"]
            unchanged={**before,"reduction":0.0}
            variants={"unfiltered":witness["variants"]["lit_adapted_add_only"],
                      "overall":unchanged,"spatial":unchanged}
            report={"valid":False,"reason":"photometric_gate"}
            if witness["gate"]["applied"]:
                rgb,truth=read_object([row])
                guide=raster(row)
                masks,gate=propose(rgb,guide)
                proposal=masks["lit_adapted_add_only"]
                if quality(guide,truth)!=before or quality(proposal,truth)!={k:variants["unfiltered"][k] for k in before}:
                    raise ValueError("Photometric inputs did not reproduce")
                report=consistency(rgb,guide,gate)
                if report["valid"] and report["fraction"]>=.80:
                    variants["overall"]=variants["unfiltered"]
                    if report["cell_p10"]>=.60:
                        variants["spatial"]=variants["unfiltered"]
                print(group,row["guide"],witness["image"],report.get("fraction"),report.get("cell_p10"),flush=True)
                del rgb,truth,masks,guide,proposal
            records[group].append({**{k:witness[k] for k in ("image","guide","truth_sha256","gesture_sha256")},
                                  "before":before,"variants":variants,"cross_validation":report})
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    p=raw/f"b5-guided-optical-spatial-gate-v001-{stamp}.json"
    write_json(p,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                  "candidate_result_sha256":sha256(prior_path),"minimum_overall_compatibility":.8,"minimum_cell_p10":.6,
                  "minimum_cell_samples":30,"grid_side":8,"reserved_test_opened":False,
                  "records":records,"summary":{k:summarize(v,tuple(v[0]["variants"])) for k,v in records.items()},
                  "seconds":monotonic()-start})
    print(p,flush=True)


if __name__=="__main__":
    run()
