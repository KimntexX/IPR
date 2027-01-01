"""Train a small gesture adapter while freezing SAM 2.1 Large end to end."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
import random
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from torch import nn
from torch.nn import functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from sam_photo_fit import mask_loss
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_adaptation import cached_training
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import predict


class GestureAdapter(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers=nn.Sequential(nn.Conv2d(1,8,3,padding=1),nn.SiLU(),
                                  nn.Conv2d(8,8,3,padding=1),nn.SiLU(),nn.Conv2d(8,1,3,padding=1))
        nn.init.zeros_(self.layers[-1].weight)
        nn.init.zeros_(self.layers[-1].bias)

    def forward(self,prompt):
        # Keep the residual bounded in the same units as the original mask prompt.
        return prompt+2*torch.tanh(self.layers(prompt/4))


def training_loss(model, sample, device):
    features,points,labels,prompt,truth=sample
    high0,high1,embedding=(x.to(device,torch.float32) for x in features)
    points=torch.from_numpy(points).to(device)[None]
    labels=torch.from_numpy(labels).to(device)[None]
    prompt=torch.from_numpy(prompt).to(device)[None]
    truth=torch.from_numpy(truth).to(device)[None,None]
    sparse,dense=model.sam_prompt_encoder(points=(points,labels),boxes=None,masks=prompt)
    logits,*_=model.sam_mask_decoder(image_embeddings=embedding,
        image_pe=model.sam_prompt_encoder.get_dense_pe(),sparse_prompt_embeddings=sparse,
        dense_prompt_embeddings=dense,multimask_output=False,repeat_image=False,
        high_res_features=[high0,high1])
    target=(truth==255).to(logits.dtype)
    contrast=F.max_pool2d(target,5,stride=1,padding=2)+F.max_pool2d(-target,5,stride=1,padding=2)
    weight=(truth!=128)*(1+2*contrast)
    local=(F.binary_cross_entropy_with_logits(logits,target,reduction="none")*weight).sum()/weight.sum().clamp_min(1)
    return .5*mask_loss(logits,truth).mean()+.5*local


def evaluate(rows, predictor, budget):
    scores,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            if last!=row["object_id"]:
                rgb,truth=read_object([row])
                last=row["object_id"]
            guide=raster(row)
            crop=bounding_crop(guide)
            local=predict(predictor,rgb[crop],guide[crop])
            if local is None:
                raise ValueError("Missing global predicted mask")
            result=guide.copy()
            result[crop]=local
            first,after=quality(guide,truth),quality(result,truth)
            scores.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                           "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                           "baseline":first,"scores":{**after,"reduction":improvement(first,after),
                           "detail":boundary_scores(result,reference_features(truth,guide))}})
    return scores


def run(plan_path,output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    device=torch.device("cuda")
    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()
    rng=random.Random(plan["seed"])

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Prompt adaptation exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Prompt adaptation exceeded process budget")

    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device=device,
                     apply_postprocessing=False).eval()
    model.requires_grad_(False)
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    adapter=GestureAdapter().to(device)
    setup=read_json(Path(plan["manual_train"]))
    real,missing=collect(setup,Path(setup["annotations"]),"train")
    if missing:
        raise ValueError("Missing genuine training gestures")
    synthetic=[r for r in read_json(Path(plan["synthetic_train"]))["records"] if r["split"]=="train"]
    locked=read_json(Path(plan["reserve_catalog"]))["cases"]
    excluded=set(plan["excluded_groups"])
    selected = lambda row: row["leakage_group"] not in excluded and "6V1A9539" not in row["image"].upper()
    synthetic=list(filter(selected,synthetic))
    real=list(filter(selected,real))
    dev=load_cases(read_json(Path(plan["confirmation"])))
    for identity in ("capture_id","leakage_group","source_sha256"):
        if {row[identity] for row in synthetic+real}&{r[identity] for r in dev}:
            raise ValueError(f"Overlap with development evaluation: {identity}")
    for identity in ("capture_id","leakage_group"):
        if {r[identity] for r in synthetic+real+dev}&{r[identity] for r in locked}:
            raise ValueError(f"Overlap with final reserve: {identity}")
    assets=Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)
    s,audit_s=cached_training(synthetic,predictor,budget)
    r,audit_r=cached_training(real,predictor,budget)
    if not s or not r:
        raise ValueError("Training requires simulated and genuine gestures")
    print(f"Prepared {len(audit_s)} simulated and {len(audit_r)} genuine masks",flush=True)
    anchors=read_json(Path(plan["capacity_result"]))["records"]
    expected={(x["object_id"],x["guide"]):x["variants"]["large_global"] for x in anchors}
    optimizer=torch.optim.AdamW(adapter.parameters(),lr=plan["learning_rate"])
    milestones,losses={},[]
    handle=model.sam_prompt_encoder.mask_downscaling.register_forward_pre_hook(
        lambda _module,args:(adapter(args[0]),))
    try:
        initial=evaluate(dev,predictor,budget)
        for row in initial:
            ref=expected[row["object_id"],row["guide"]]
            if any(ref[key]!=row["scores"][key] for key in ("false_added","missing")):
                raise ValueError("Zero adapter does not reproduce frozen Large model")
        milestones["0"]=initial
        for step in range(1,max(plan["milestones"])+1):
            budget()
            source=r if step%3==0 else s
            group=rng.choice(sorted(source))
            value=training_loss(model,rng.choice(source[group]),device)
            optimizer.zero_grad(set_to_none=True)
            value.backward()
            torch.nn.utils.clip_grad_norm_(adapter.parameters(),1,error_if_nonfinite=True)
            optimizer.step()
            losses.append(float(value.detach()))
            if step%128==0:
                print(f"{step}/{max(plan['milestones'])}: {sum(losses[-128:])/128:.4f}",flush=True)
            if step in plan["milestones"]:
                torch.save(adapter.state_dict(),assets/f"adapter-{step}.pt")
                milestones[str(step)]=evaluate(dev,predictor,budget)
        case=plan["diagnostic"]
        shape=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area=bounding_crop(guide)
        with torch.inference_mode():
            mask=predict(predictor,rgb[area],guide[area])
        if mask is None:
            raise ValueError("Missing diagnostic mask")
        x,y,_,_=case["view"]
        fx0,fy0,fx1,fy1=plan["arm_focus_xyxy"]
        dx,dy=area[1].start,area[0].start
        focus=np.s_[y+fy0-dy:y+fy1-dy,x+fx0-dx:x+fx1-dx]
        with Image.open(plan["draft"]) as image:
            truth=np.asarray(image)[fy0:fy1,fx0:fx1]
        original=guide[area][focus]
        missing=(truth==255)&~original
        arm={"reference_reviewed":False,"missing":int(missing.sum()),
             "missing_recovered":int((mask[focus]&missing).sum()),
             "background_added":int((mask[focus]&~original&(truth==0)).sum())}
    finally:
        handle.remove()
    summary={}
    for step,rows in milestones.items():
        values=[r["scores"]["reduction"] for r in rows if r["scores"]["reduction"] is not None]
        details=[r["scores"]["detail"] for r in rows if r["scores"]["detail"]["thin_total"]]
        summary[step]={"median_reduction":median(values),"gestures_at_85":sum(x>=.85 for x in values),
                       "regressions":sum(x<0 for x in values),
                       "thin_median":median(r["thin_retained"]/r["thin_total"] for r in details)}
    checkpoints={str(n):sha256(assets/f"adapter-{n}.pt") for n in plan["milestones"]}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"summary":summary,"records":milestones,
                       "arm_at_final_step":arm,"training_loss":losses,"checkpoints":checkpoints,
                       "adapter_parameters":sum(p.numel() for p in adapter.parameters()),
                       "training_synthetic":audit_s,"training_real":audit_r,
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
