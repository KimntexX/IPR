"""Evaluate HR-SegRefiner on the preselected IPR development diagnostics."""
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
from guided_hr_segrefiner import infer,load_refiner
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster,read_object
from study_guided_occlusion_brackets import metrics
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, panel, quality


def run(plan_path,output):
    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()
    assets=Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)

    def guard():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("HR-SegRefiner pilot exceeded time or system RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.max_memory_allocated() > 5*1024**3:
            raise MemoryError("HR-SegRefiner pilot exceeded process budget")

    model,norm=load_refiner(Path(plan["upstream_source"]),Path(plan["weights"]),torch.device("cuda:0"),2)
    model.denoise_model.register_forward_pre_hook(lambda _net,_inputs:guard())
    cohorts={"current":load_cases(read_json(Path(plan["confirmation"]))),
             "historical":read_json(Path(plan["historical"]))["records"]}
    witnesses=read_json(Path(plan["audit_result"]))["records"]
    selected=set(plan["samples"])
    records={}
    cards=[]
    for cohort,rows in cohorts.items():
        records[cohort]=[]
        prior={(x["object_id"],x["guide"]):x for x in witnesses[cohort]}
        last=None
        for row in rows:
            if Path(row["image"]).stem.upper() not in selected:
                continue
            guard()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            before=quality(guide,truth)
            expected=prior[row["object_id"],row["guide"]]
            if before!=expected["before"] or row["truth_sha256"]!=expected["truth_sha256"] or row["gesture_mask_sha256"]!=expected["gesture_sha256"]:
                raise ValueError("Diagnostic changed")
            crop=bounding_crop(guide)
            t0=monotonic()
            local=infer(model,norm,rgb[crop],guide[crop],plan["seed"])
            elapsed=monotonic()-t0
            mask=guide.copy()
            mask[crop]=local
            scores=metrics(mask,truth,before,reference_features(truth,guide))
            records[cohort].append({k:expected[k] for k in ("image","object_id","guide","truth_sha256","gesture_sha256","before")}
                                   |{"candidate":scores,"previous_best_mask":expected["selected_by_truth"],"inference_seconds":elapsed})
            cards.append(f'<h2>{expected["image"]} &middot; {row["guide"]}</h2><section>'+panel(
                assets, f'{row["object_id"]}-{row["guide"]}', rgb[crop],
                {"Guide":guide[crop],"HR-SegRefiner":local,"Reference":truth[crop]==255})+'</section>')
            print(f'{cohort} {expected["image"]} {row["guide"]}: {scores["reduction"]:.4f}, {elapsed:.1f}s',flush=True)
    if sum(map(len,records.values()))!=2*len(selected):
        raise ValueError("Explicit diagnostic selection incomplete")
    raw=plan["diagnostic"]
    size=(6959,4639)
    rgb=np.memmap(raw["rgb"],dtype=np.uint8,mode="r",shape=(*size,3))
    guide=np.memmap(raw["guide"],dtype=np.bool_,mode="r",shape=size)
    crop=bounding_crop(guide)
    x,y,_,_=raw["view"]
    x0,y0,x1,y1=plan["arm_focus_xyxy"]
    focus=np.s_[y+y0-crop[0].start:y+y1-crop[0].start,x+x0-crop[1].start:x+x1-crop[1].start]
    with Image.open(plan["draft"]) as frame:
        truth=np.asarray(frame)[y0:y1,x0:x1]
    t0=monotonic()
    local=infer(model,norm,rgb[crop],guide[crop],plan["seed"])
    elapsed=monotonic()-t0
    before=quality(guide[crop][focus],truth)
    arm=metrics(local[focus],truth,before,reference_features(truth,guide[crop][focus]))
    print(f'6V1A9539: {arm["reduction"]:.4f}, {elapsed:.1f}s',flush=True)
    cards.append('<h2>6V1A9539 &middot; bras</h2><section>'+panel(assets,"arm",rgb[crop][focus],
        {"Guide":guide[crop][focus],"HR-SegRefiner":local[focus],"Reference provisoire":truth==255})+'</section>')
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>HR-SegRefiner</title>'
        '<style>body{background:#20252b;color:#eee;font:16px system-ui;margin:24px}section{display:grid;'
        'grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:12px}figure{margin:0}img{width:100%}</style>'
        '<h1>HR-SegRefiner et le geste initial</h1>'+''.join(cards)+'</html>',encoding="utf-8")
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),"plan_sha256":sha256(plan_path),
                       "records":records,"arm_9539":{"before":before,"candidate":arm,"provisional_reference":True,
                                                    "inference_seconds":elapsed},"peak_cuda_bytes":torch.cuda.max_memory_allocated(),
                       "reserved_test_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
