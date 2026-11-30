"""Train native residual edits on SAM masks using session-separated IPR labels."""
import argparse
from collections import defaultdict
from datetime import datetime,timezone
from pathlib import Path
import random
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from guided_cutout_cnn import GuidedCutout,boundary_loss,masked_loss
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import native_patches,predict,raster,read_object,tensor
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop,quality
from study_guided_sam_weak_native import weak_prompt


def pool(plan,cohorts):
    excluded=read_json(Path(plan["reserve_catalog"]))["cases"]
    dev=[r for rows in cohorts.values() for r in rows]
    forbidden_sessions={r["leakage_group"] for r in excluded+dev} | set(plan["excluded_groups"])
    forbidden_captures={r["capture_id"] for r in excluded+dev}
    forbidden_hashes={r["source_sha256"] for r in dev}
    work=read_json(Path(plan["manual_train"]))
    actual,missing=collect(work,Path(work["annotations"]),"train")
    if missing:
        raise ValueError("User training gestures incomplete")
    actual+=read_json(Path(plan["assistant_train"]))["records"]
    synthetic=read_json(Path(plan["synthetic_train"]))["records"]

    def allowed(row):
        return (row["split"]=="train" and row["leakage_group"] not in forbidden_sessions
                and row["capture_id"] not in forbidden_captures and row["source_sha256"] not in forbidden_hashes
                and "6V1A9539" not in row["image"].upper())

    return [list(filter(allowed,items)) for items in (synthetic,actual)]


def extract(rows,predictor,rng,guard,side,band,load_guide,patch_sampler):
    dataset=defaultdict(list)
    records=[]
    last=None
    with torch.inference_mode():
        for row in sorted(rows,key=lambda r:r["object_id"]):
            guard()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            gesture=load_guide(row)
            base=weak_prompt(predictor,rgb,gesture)
            if base.any() and (~base).any():
                patches=patch_sampler(rgb,truth,base,rng,count=4,side=side,use_context=True,band_radius=band)
                dataset[row["capture_id"]].extend(patches)
                records.append({k:row[k] for k in ("image","object_id","guide","capture_id","source_sha256","truth_sha256","origin")})
            if len(records)%16==0:
                print("Prepared",len(records),flush=True)
    return dataset,records


def standard_loss(mask,edge,label,base,active):
    return masked_loss(mask,label,base,active,(2,2))+.3*boundary_loss(edge,label,active)


def fit(model,sets,plan,rng,guard,loss_function):
    device=next(model.parameters()).device
    optimizer=torch.optim.AdamW(model.parameters(),lr=plan["learning_rate"])
    ids=[sorted(source) for source in sets]
    if min(map(len,ids))<2:
        raise ValueError("Not enough independent training captures")
    values=[]
    model.train()
    for step in range(1,plan["steps"]+1):
        guard()
        rows=[]
        for source,keys,count in zip(sets,ids,(3,1),strict=True):
            rows.extend(rng.choice(source[k]) for k in rng.sample(keys,count))
        inputs=torch.stack([tensor(row,device) for row in rows])
        active=torch.from_numpy(np.stack([row[3] for row in rows])).to(device)[:,None]
        label=torch.from_numpy(np.stack([row[4] for row in rows])).to(device)[:,None]
        overview=torch.from_numpy(np.stack([row[5] for row in rows])).to(device).permute(0,3,1,2).float()/255
        indices=torch.from_numpy(np.stack([row[6] for row in rows])).to(device)
        mask,edge=model(inputs,model.encode_context(overview),indices,return_boundary=True)
        score=loss_function(mask,edge,label,inputs[:,3:4],active)
        optimizer.zero_grad(set_to_none=True)
        score.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(),1,error_if_nonfinite=True)
        optimizer.step()
        values.append(float(score.detach()))
        if step%128==0:
            print(step,"/",plan["steps"],round(sum(values[-128:])/128,4),flush=True)
    return values


def run(plan_path,output,*,loss_function=standard_loss,load_train_guide=raster,patch_sampler=native_patches):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    plan=read_json(plan_path)
    if output.exists():
        raise FileExistsError(output)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()
    device=torch.device("cuda")
    rng=random.Random(plan["seed"])

    def guard():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Learned native refinement exceeded system budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Learned native refinement exceeded process budget")

    network=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device=device,
                        apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(network,max_hole_area=0,max_sprinkle_area=0)
    datasets={"current":load_cases(read_json(Path(plan["confirmation"]))),
              "historical":read_json(Path(plan["historical"]))["records"]}
    raw_train=pool(plan,datasets)
    collected=[extract(items,predictor,rng,guard,plan["patch"],plan["correction_band"],load_train_guide,patch_sampler) for items in raw_train]
    cache=[item[0] for item in collected]
    print("Training gestures",*(len(item[1]) for item in collected),flush=True)
    net=GuidedCutout(use_context=True,supervise_boundary=True).to(device)
    curve=fit(net,cache,plan,rng,guard,loss_function)
    proof=[item[1] for item in collected]
    del collected,cache
    assets=Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)
    checkpoint=assets/"native-refiner.pt"
    torch.save(net.state_dict(),checkpoint)
    net.eval()
    prior=read_json(Path(plan["native_reference"]))
    records={}

    def score(rgb,guide,truth,witness):
        with torch.inference_mode():
            base=weak_prompt(predictor,rgb,guide)
        before=quality(guide,truth)
        features=reference_features(truth,guide)
        start_mask=metrics(base,truth,before,features)
        if start_mask!=witness:
            raise RuntimeError("SAM weak prompt changed")
        improved=predict(net,rgb,base,device,guard,core=384,halo=96,band_radius=plan["correction_band"])
        variants={"weak_single":start_mask}
        for name,mask in (("refined",improved),("add_only",base|improved),("remove_only",base&improved)):
            variants[name]=metrics(mask,truth,before,features)
        return before,variants

    for cohort,rows in datasets.items():
        records[cohort]=[]
        last=None
        for row,witness in zip(rows,prior["records"][cohort],strict=True):
            guard()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                raise ValueError("Evaluation annotations changed")
            before,variants=score(rgb,raster(row),truth,witness["variants"]["weak_single"])
            records[cohort].append({**{k:witness[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                                    "before":before,"variants":variants})
            print(cohort,len(records[cohort]),round(variants["refined"]["reduction"],3),flush=True)
    case=plan["diagnostic"]
    size=(6959,4639)
    rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*size,3))
    guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=size)
    crop=bounding_crop(guide)
    ox,oy,_,_=case["view"]
    x0,y0,x1,y1=plan["arm_focus_xyxy"]
    focus=np.s_[oy+y0-crop[0].start:oy+y1-crop[0].start,ox+x0-crop[1].start:ox+x1-crop[1].start]
    truth=np.full(guide[crop].shape,128,np.uint8)
    with Image.open(plan["draft"]) as img:
        truth[focus]=np.asarray(img)[y0:y1,x0:x1]
    before,variants=score(rgb[crop],guide[crop],truth,prior["arm_9539"]["variants"]["weak_single"])
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),"plan_sha256":sha256(plan_path),
        "records":records,"summary":{k:summarize(v,tuple(v[0]["variants"])) for k,v in records.items()},
        "arm_9539":{"before":before,"variants":variants,"provisional_reference":True},
        "training_synthetic":proof[0],"training_freehand":proof[1],"loss":curve,
        "checkpoint":str(checkpoint),"checkpoint_sha256":sha256(checkpoint),
        "parameters":sum(p.numel() for p in net.parameters()),"peak_cuda_bytes":torch.cuda.max_memory_allocated(),
        "reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output)
