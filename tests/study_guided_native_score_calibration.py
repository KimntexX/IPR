"""Measure reliability of native edit scores on the frozen development cohorts."""
import argparse
from datetime import datetime,timezone
from pathlib import Path
from time import monotonic

import numpy as np
import psutil
import torch
from PIL import Image

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from guided_cutout_cnn import GuidedCutout
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import predict,raster,read_object
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop,quality


class Threshold:
    def __init__(self,model,value):
        self.model=model
        self.value=value
        self.use_context=model.use_context

    def encode_context(self,overview):
        return self.model.encode_context(overview)

    def __call__(self,*args):
        return self.model(*args)-self.value


def masks_from_cache(record, shape):
    path=Path(record["cache"])
    if sha256(path)!=record["cache_sha256"]:
        raise ValueError("Orientation cache changed")
    with np.load(path,allow_pickle=False) as archive:
        if tuple(archive["shape"]) != shape:
            raise ValueError("Orientation cache size differs from native image")
        return {key:np.unpackbits(archive[key],count=int(np.prod(shape))).reshape(shape).astype(bool)
                for key in ("weak_single","majority","strong_change")}


def add_precision(old,new,truth):
    edit=new&~old
    return {"foreground":int((edit&(truth==255)).sum()),
            "background":int((edit&(truth==0)).sum()),
            "uncertain":int((edit&(truth==128)).sum())}


def run(plan_path,output):
    plan=read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()
    device=torch.device("cuda")
    model=GuidedCutout(use_context=True,supervise_boundary=True).to(device)
    model.load_state_dict(torch.load(plan["checkpoint"],map_location="cpu",weights_only=True),strict=True)
    model.eval()

    def guard():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Calibration exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Calibration exceeded process budget")

    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    frozen=read_json(Path(plan["native_result"]))
    caches=read_json(Path(plan["orientation_result"]))

    def score(rgb,guide,truth,main,orientation):
        first=quality(guide,truth)
        features=reference_features(truth,guide)
        masks=masks_from_cache(orientation,guide.shape)
        baseline=masks["weak_single"]
        measured=metrics(baseline,truth,first,features)
        if measured!=main["variants"]["weak_single"]:
            raise RuntimeError("Cached start mask does not match training study")
        detailed={"weak_single":measured}
        extras={}
        for label,threshold in (("raw",0.),("p75",1.0986122887),("p90",2.1972245773)):
            guard()
            modified=predict(Threshold(model,threshold),rgb,baseline,device,guard,
                             core=384,halo=96,band_radius=plan["correction_band"])
            extra=baseline|modified
            detailed[label+"_add"]=metrics(extra,truth,first,features)
            extras[label+"_add"]=add_precision(baseline,extra,truth)
            if label=="raw":
                if detailed["raw_add"]!=main["variants"]["add_only"]:
                    raise RuntimeError("Frozen trained network did not reproduce")
                corroborated=baseline|(modified&masks["majority"])
                detailed["orientation_agreed_add"]=metrics(corroborated,truth,first,features)
                extras["orientation_agreed_add"]=add_precision(baseline,corroborated,truth)
        bins={}
        prior={"foreground":0,"background":0,"uncertain":0}
        for label in ("p90_add","p75_add","raw_add"):
            counts=extras[label]
            bins[label]={k:counts[k]-prior[k] for k in counts}
            if min(bins[label].values())<0:
                raise RuntimeError("Increasing threshold created additional pixels")
            prior=counts
        return first,detailed,extras,bins

    records={}
    for cohort,rows in cohorts.items():
        records[cohort]=[]
        prior={(r["object_id"],r["guide"]):r for r in frozen["records"][cohort]}
        orientation={(r["object_id"],r["guide"]):r for r in caches["records"][cohort]}
        last=None
        for row in rows:
            guard()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            match=prior[last,row["guide"]]
            aux=orientation[last,row["guide"]]
            for sampled in (match,aux):
                if (sampled["truth_sha256"],sampled["gesture_sha256"])!=(row["truth_sha256"],row["gesture_mask_sha256"]):
                    raise ValueError("Changed development annotations")
            first,variants,edits,bins=score(rgb,raster(row),truth,match,aux)
            records[cohort].append({**{k:match[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                    "before":first,"variants":variants,"edits":edits,"incremental_confidence_bins":bins})
            print(cohort,len(records[cohort]),round(variants["p90_add"]["reduction"],3),flush=True)
    case=plan["diagnostic"]
    shape=(6959,4639)
    rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
    guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
    crop=bounding_crop(guide)
    x,y,_,_=case["view"]
    x0,y0,x1,y1=plan["arm_focus_xyxy"]
    focus=np.s_[y+y0-crop[0].start:y+y1-crop[0].start,x+x0-crop[1].start:x+x1-crop[1].start]
    truth=np.full(guide[crop].shape,128,np.uint8)
    with Image.open(plan["draft"]) as image:
        truth[focus]=np.asarray(image)[y0:y1,x0:x1]
    first,variants,edits,bins=score(rgb[crop],guide[crop],truth,frozen["arm_9539"],caches["arm_9539"])
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),"plan_sha256":sha256(plan_path),
        "records":records,"summary":{c:summarize(rows,tuple(rows[0]["variants"])) for c,rows in records.items()},
        "arm_9539":{"before":first,"variants":variants,"edits":edits,"incremental_confidence_bins":bins,"provisional_reference":True},
        "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    argv=parser.parse_args()
    run(argv.plan,argv.output)
