"""Generate dense synthetic IPR training masks from human error profiles."""
import hashlib
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil

from audit_guided_gesture_distribution import stats
from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate
from study_guided_native_sam_refiner import pool


def signed_shells(subject):
    distance=np.where(subject,32,-32).astype(np.float32)
    for radius in (32,16,8,4,2,1):
        band=dilate(subject,radius)&dilate(~subject,radius)
        distance[band&subject]=radius
        distance[band&~subject]=-radius
    return distance


def error_priorities(subject,rng,kind):
    height,width=subject.shape
    size=(width,height)
    scaled=tuple(max(1,round(512*v/max(size))) for v in size)
    coarse=np.asarray(Image.fromarray(subject).resize(scaled,Image.Resampling.NEAREST))
    distance=np.asarray(Image.fromarray(signed_shells(coarse)).resize(size,Image.Resampling.BILINEAR))
    lobe=Image.fromarray(rng.normal(0,1,(6,6)).astype(np.float32)).resize(size,Image.Resampling.BILINEAR)
    ripple=Image.fromarray(rng.normal(0,1,(21,21)).astype(np.float32)).resize(size,Image.Resampling.BILINEAR)
    amplitude=5 if kind=="trace" else 9
    return distance+amplitude*np.asarray(lobe)+1.5*np.asarray(ripple)


def pick(mask, priority, count, *, highest):
    indices=np.flatnonzero(mask)
    bounded=min(count,len(indices))
    if not bounded:
        return indices[:0]
    values=priority.ravel()[indices]
    if highest:
        indices=indices[np.argpartition(values,len(indices)-bounded)[-bounded:]]
    else:
        indices=indices[np.argpartition(values,bounded-1)[:bounded]]
    return indices


def simulate(truth,rng,kind,missing,added):
    subject=truth==255
    ys,xs=np.nonzero(subject)
    if not len(ys) or kind not in {"paint","trace"} or not 0<=missing<1 or added<0:
        raise ValueError("Invalid dense synthetic gesture input")
    margin=max(32,round(max(xs.max()-xs.min(),ys.max()-ys.min())*.22))
    l,r=max(0,xs.min()-margin),min(subject.shape[1],xs.max()+margin+1)
    t,b=max(0,ys.min()-margin),min(subject.shape[0],ys.max()+margin+1)
    del ys,xs
    roi=np.s_[t:b,l:r]
    labels=truth[roi]
    chosen=subject[roi].copy()
    count=int(chosen.sum())
    priority=error_priorities(chosen,rng,kind)
    remove=pick(chosen,priority,round(missing*count),highest=False)
    add=pick(labels==0,priority,round(added*count),highest=True)
    chosen.ravel()[remove]=False
    chosen.ravel()[add]=True
    result=subject.copy()
    result[roi]=chosen
    return result


def run():
    raw=Path("docs/validation/raw")
    source=raw/"b5-guided-native-sam-refiner-plan-v001-20261126T184652Z.json"
    audit=raw/"b5-guided-gesture-distribution-v001-20261127T105232Z.json"
    plan=read_json(source)
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    synthetic,_=pool(plan,cohorts)
    audit_records=read_json(audit)["records"]
    human={kind:[r for r in audit_records if r["source"]=="train_human" and r["gesture"]==kind] for kind in ("paint","trace")}
    if len(synthetic)!=76 or any(len(rows)!=7 for rows in human.values()):
        raise ValueError("Frozen training groups changed")
    eligible_source_sha={r["source_sha256"] for r in audit_records if r["source"]=="train_synthetic"}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    assets=Path("build-patch_detection")/f"guided-dense-synthetic-{stamp}"
    assets.mkdir()
    counter={kind:0 for kind in human}
    records,report=[],[]
    start=monotonic()
    for row in sorted(synthetic,key=lambda r:(r["capture_id"],r["object_id"],r["guide"])):
        if psutil.virtual_memory().percent>=92 or monotonic()-start>600:
            raise RuntimeError("Synthetic preparation exceeded resource budget")
        kind=row["guide"]
        profiles=human[kind]
        sequence=counter[kind]
        profile=profiles[sequence%len(profiles)]
        counter[kind]+=1
        if row["source_sha256"] not in eligible_source_sha or sha256(row["truth"])!=row["truth_sha256"]:
            raise ValueError("Synthetic reference changed")
        with Image.open(row["truth"]) as source_image:
            truth=np.asarray(source_image)
        target={key:profile[key]/profile["subject_pixels"] for key in ("missing","added")}
        key=f'{row["object_id"]}-{kind}'
        seed=int(hashlib.sha256(key.encode()).hexdigest()[:16],16)
        guide=simulate(truth,np.random.default_rng(seed),kind,**target)
        result=stats(guide,truth)
        if not guide.any() or result["missing"]+result["added"]==0:
            raise ValueError(f"Degenerate synthetic record {key}")
        bitmap=assets/f"{key}.png"
        Image.fromarray(guide.astype(np.uint8)*255).save(bitmap)
        metadata={k:v for k,v in row.items() if k not in {"entries","guide_raster_sha256","origin"}}
        records.append({**metadata,"origin":"synthetic_dense_warp","guide_path":str(bitmap),"guide_sha256":sha256(bitmap)})
        report.append({"case":key,"guide":kind,"capture_id":row["capture_id"],"reference_sha256":row["truth_sha256"],
                       "profile_capture_id":profile["capture"],"target":target,"mask_sha256":sha256(bitmap),**result})
        del guide,truth
    metrics={}
    for kind in human:
        subset=[r for r in report if r["guide"]==kind]
        metrics[kind]={key:float(np.median([r[key]/r["subject_pixels"] for r in subset]))
                       for key in ("added","missing","far_added","far_missing")}
        metrics[kind]["iou"]=float(np.median([r["initial_iou"] for r in subset]))
    manifest=assets/"manifest.json"
    write_json(manifest,{"schema_version":1,"records":records,"origin":"synthetic_dense_warp"})
    proof=raw/f"b5-guided-dense-synthetic-v001-{stamp}.json"
    write_json(proof,{"schema_version":1,"created_utc":stamp,"source_plan_sha256":sha256(source),
                      "source_audit_sha256":sha256(audit),"generator_sha256":sha256(__file__),"manifest":str(manifest),
                      "manifest_sha256":sha256(manifest),"training_records":len(report),"records":report,"summary":metrics,
                      "reserved_test_opened":False,"seconds":monotonic()-start})
    print(proof,metrics,flush=True)


if __name__=="__main__":
    run()
