"""Test a coherent horizontal contour as a guard for photometric extensions."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import read_object,raster
from study_guided_dense_refiner import load_guide
from study_guided_native_sam_refiner import pool
from study_guided_occlusion_brackets import metrics
from study_guided_optical_surface import propose
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality


def horizon(rgb,guide):
    h,w=guide.shape
    coverage=float(guide[:max(1,round(h*.01))].any(axis=0).mean())
    if coverage<.65:
        return None,{"top_coverage":coverage,"reason":"insufficient_header_support"}
    side=512
    dims=(max(1,round(w*side/max(h,w))),max(1,round(h*side/max(h,w))))
    photo=np.asarray(Image.fromarray(rgb).resize(dims,Image.Resampling.BOX),dtype=np.float32)/255
    shape=np.asarray(Image.fromarray(guide).resize(dims,Image.Resampling.NEAREST))
    ph,pw=shape.shape
    separation=max(3,round(ph*.018))
    bands=[]
    for cols in np.array_split(np.arange(pw),16):
        ys,xs=np.nonzero(shape[:,cols])
        if not len(ys):
            continue
        bottom=np.quantile(ys,.97)
        if not .18*ph<=bottom<=.86*ph:
            continue
        columns=photo[:,cols].mean(axis=1)
        prefix=np.pad(columns.cumsum(axis=0),((1,0),(0,0)))
        centers=np.arange(max(separation,round(bottom-.14*ph)),min(ph-separation,round(bottom+.09*ph))+1)
        if not len(centers):
            continue
        difference=(prefix[centers+separation]+prefix[centers-separation]-2*prefix[centers])/separation
        strength=np.linalg.norm(difference,axis=1)
        j=int(strength.argmax())
        bands.append((float(cols.mean()),float(centers[j]),float(strength[j])))
    if len(bands)<12:
        return None,{"top_coverage":coverage,"reason":"insufficient_border_bands","bands":bands}
    xs,ys,strength=np.asarray(bands).T
    median=float(np.median(ys))
    matched=(np.abs(ys-median)<=.045*ph)&(strength>=.035)
    if matched.sum()<12:
        return None,{"top_coverage":coverage,"reason":"no_coherent_horizontal_boundary","bands":bands,
                     "matched_bands":int(matched.sum()),"median_row_proxy":median}
    line=np.interp(np.arange(w)*pw/w,xs[matched],ys[matched])*h/ph
    return line,{"top_coverage":coverage,"reason":"applied","bands":bands,"matched_bands":int(matched.sum()),
                 "median_row_proxy":median,"proxy_height":ph,"line_min_max_native":[float(line.min()),float(line.max())]}


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-dense-refiner-plan-v001-20261127T105559Z.json"
    external_path=raw/"b5-guided-optical-gate-transfer-v001-20261127T112020Z.json"
    internal_path=raw/"b5-guided-optical-spatial-gate-v001-20261127T111724Z.json"
    plan,external,internal=map(read_json,(plan_path,external_path,internal_path))
    dev={"current":load_cases(read_json(Path(plan["confirmation"]))),
         "historical":read_json(Path(plan["historical"]))["records"]}
    training=sum(pool(plan,dev),[])
    case_map={}
    for row in training:
        key=(row["source_sha256"],row["truth_sha256"],row["guide"],row["origin"])
        if key in case_map:
            raise ValueError("Duplicate training gesture identity")
        case_map[key]=row
    rows=[]
    for group,group_rows in external["records"].items():
        for record in group_rows:
            if record["route"]=="accepted":
                key=(record["source_sha256"],record["truth_sha256"],record["kind"],record["origin"])
                rows.append((group,case_map[key],record["proposal"]))
    for group,records in internal["records"].items():
        for row,record in zip(dev[group],records,strict=True):
            info=record["cross_validation"]
            if info["valid"] and info["fraction"]>=.8 and info["cell_p10"]>=.6:
                rows.append((group,row,record["variants"]["spatial"]))
    start,process=monotonic(),psutil.Process()
    records=[]
    for source,row,witness in rows:
        if monotonic()-start>400 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
            raise RuntimeError("Horizon study exceeded resource budget")
        rgb,truth=read_object([row])
        guide=load_guide(row)
        proposals,_=propose(rgb,guide)
        selected=proposals["lit_adapted_add_only"]
        if quality(selected,truth)!={k:witness[k] for k in ("missing","false_added")}:
            raise ValueError("Frozen photometric counts differ")
        line,diagnostic=horizon(rgb,guide)
        masks={"optical":selected}
        for slack in (0,.02):
            if line is None:
                admitted=selected
            else:
                above=np.arange(guide.shape[0])[:,None] < line[None,:]+slack*guide.shape[0]
                admitted=guide|(selected&above)
            masks[f"cap_{slack:g}"]=admitted
        before=quality(guide,truth)
        details=reference_features(truth,guide)
        variants={k:metrics(mask,truth,before,details) for k,mask in masks.items()}
        records.append({"origin":source,"image":Path(row["image"]).name,"kind":row["guide"],"object_id":row["object_id"],
                        "truth_sha256":row["truth_sha256"],"source_sha256":row["source_sha256"],"initial":before,
                        "horizon":diagnostic,"variants":variants})
        print(source,records[-1]["image"],row["guide"],diagnostic["reason"],
              {k:round(v["reduction"],4) for k,v in variants.items()},flush=True)
        del masks,rgb,truth,guide,proposals,details
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-optical-horizon-cap-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                      "gate_sha256":sha256(internal_path),"transfer_sha256":sha256(external_path),
                      "sample_selection":"Seven previously accepted gestures, three photos; exploratory only",
                      "reserved_test_opened":False,"seconds":monotonic()-start,"records":records})
    print(output,flush=True)


if __name__=="__main__":
    run()
