"""Learn a native-resolution correction of a frozen whole-object proposal."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
import random
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch
from torch import nn
from torch.nn import functional as F

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from guided_cutout_cnn import GuidedCutout
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, feature_planes, raster, read_object
from study_guided_sam_mask import bounding_crop, improvement, panel, quality
from study_guided_sam_tiles import predict


RADIUS = 96


def features(rgb, guide, proposal):
    sam = feature_planes(rgb,proposal)[2]
    user = feature_planes(rgb,guide)[2]
    # Pack the training cache tightly. Distances retain signed integer codes.
    return np.concatenate((rgb,proposal[:,:,None],sam[:,:,None].view(np.uint8),
                           guide[:,:,None],user[:,:,None].view(np.uint8)),axis=2)


def model_input(tensor):
    rgb = tensor[:,:3].float()/255
    masks = tensor[:,[3,5]].float()
    distances = tensor[:,[4,6]].contiguous().view(torch.int8).float()/32
    return torch.cat((rgb,masks[:,0:1],distances[:,0:1],masks[:,1:2],distances[:,1:2]),dim=1)


def make_refiner():
    model = GuidedCutout()
    model.encoder[0][0] = nn.Conv2d(7,16,3,padding=1)
    return model


def editable(proposal):
    return dilate(proposal,RADIUS)&dilate(~proposal,RADIUS)


def sample_patches(rgb, guide, proposal, labels, rng, count):
    band = editable(proposal)
    fg = labels==255
    known = labels!=128
    available = np.argwhere((band&known)[::8,::8])
    mistakes = np.argwhere((band&known&(fg!=proposal))[::8,::8])
    side = 192
    h,w = proposal.shape
    if not available.size or min(h,w)<side:
        return
    for idx in range(count):
        pool = mistakes if idx%2==0 and mistakes.size else available
        y,x = pool[rng.randrange(len(pool))]*8
        yy,xx = np.clip((int(y)+rng.randrange(-28,29)-side//2,int(x)+rng.randrange(-28,29)-side//2),
                        0,(h-side,w-side))
        y0,x0 = max(0,yy-32),max(0,xx-32)
        roi = np.s_[y0:yy+side+32,x0:xx+side+32]
        interior = np.s_[yy-y0:yy-y0+side,xx-x0:xx-x0+side]
        patch = np.s_[yy:yy+side,xx:xx+side]
        yield features(rgb[roi],guide[roi],proposal[roi])[interior].copy(),labels[patch].copy(),band[patch].copy()


def training_pool(rows, predictor, rng, count, budget):
    samples, proof = defaultdict(list),[]
    cached_id = None
    for row in sorted(rows,key=lambda r:r["object_id"]):
        budget()
        if row["object_id"]!=cached_id:
            rgb,labels = read_object([row])
            cached_id = row["object_id"]
        guide = raster(row)
        if not guide.any():
            continue
        crop = bounding_crop(guide)
        with torch.inference_mode():
            pred = predict(predictor,rgb[crop],guide[crop])
        if pred is None:
            continue
        batch = list(sample_patches(rgb[crop],guide[crop],pred,labels[crop],rng,count))
        if batch:
            samples[row["capture_id"]].extend(batch)
        proof.append({"image":row["image"].rsplit("/",1)[-1].rsplit(chr(92),1)[-1],
                      "object_id":row["object_id"],"capture_id":row["capture_id"],"guide":row["guide"],
                      "truth_sha256":row["truth_sha256"],"patches":len(batch)})
    return samples,proof


def refine(model, rgb, guide, proposal, device, budget):
    band = editable(proposal)
    strong, free = proposal.copy(),proposal.copy()
    core,halo = 384,80
    height,width = proposal.shape
    for y in range(0,height,core):
        for x in range(0,width,core):
            target = np.s_[y:y+core,x:x+core]
            if not band[target].any():
                continue
            budget()
            y0,x0 = max(0,y-halo),max(0,x-halo)
            roi = np.s_[y0:min(y+core+halo,height),x0:min(x+core+halo,width)]
            center = np.s_[y-y0:y-y0+core,x-x0:x-x0+core]
            sample = features(rgb[roi],guide[roi],proposal[roi])
            with torch.inference_mode():
                data = torch.from_numpy(sample).to(device).permute(2,0,1)[None]
                logits = model(model_input(data))[0,0].cpu().numpy()[center]
            allowed = band[target]
            free[target][allowed] = logits[allowed]>=0
            confident = allowed & (np.abs(logits)>=.75)
            strong[target][confident] = logits[confident]>=0
    return {"residual":free,"residual_abstain":strong}


def run(path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(path)
    for name,digest in plan["hashes"].items():
        if sha256(name)!=digest:
            raise ValueError(f"Frozen input changed: {name}")
    begin,process = monotonic(),psutil.Process()
    device = torch.device("cuda")
    torch.manual_seed(plan["seed"])
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    rng = random.Random(plan["seed"])

    def budget():
        if process.memory_info().rss>4*1024**3 or psutil.virtual_memory().percent>=92:
            raise MemoryError("Residual trial exceeded RAM budget")
        if torch.cuda.memory_allocated()>5*1024**3 or monotonic()-begin>plan["max_seconds"]:
            raise RuntimeError("Residual trial exceeded VRAM or time budget")

    frozen = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",plan["weights"],device=device,
                        apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(frozen,max_hole_area=0,max_sprinkle_area=0)
    setup = read_json(Path(plan["manual_train"]))
    genuine,missing = collect(setup,Path(setup["annotations"]),"train")
    if missing:
        raise ValueError("Missing training gestures")
    synthetic = [r for r in read_json(Path(plan["synthetic_train"]))["records"] if r["split"]=="train"]
    for row in synthetic+genuine:
        if "6V1A9539" in row["image"].upper():
            raise ValueError("Diagnostic frame appears in training")
    holds = set(plan["excluded_groups"])
    genuine = [r for r in genuine if r["leakage_group"] not in holds]
    synthetic = [r for r in synthetic if r["leakage_group"] not in holds]
    compare = load_cases(read_json(Path(plan["confirmation"])))
    for key in ("capture_id","leakage_group","source_sha256"):
        if {r[key] for r in compare}&{r[key] for r in synthetic+genuine}:
            raise ValueError(f"Training shares {key} with comparison")
    checkpoint_base = read_json(Path(plan["baseline"]))["records"]
    witness = {(r["object_id"],r["guide"]):r for r in checkpoint_base}
    assets = Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)
    data_a,proof_a = training_pool(synthetic,predictor,rng,plan["synthetic_patches"],budget)
    data_b,proof_b = training_pool(genuine,predictor,rng,plan["real_patches"],budget)
    print(f"Sampled {sum(map(len,data_a.values()))} synthetic and {sum(map(len,data_b.values()))} real patches",flush=True)
    if len(data_a) < 4 or len(data_b) < 2:
        raise ValueError("Too few training capture groups")
    model = make_refiner().to(device)
    optimizer = torch.optim.AdamW(model.parameters(),lr=.0006)
    losses = []
    for step in range(plan["steps"]):
        budget()
        patches = [rng.choice(data_a[k]) for k in rng.sample(sorted(data_a),4)]
        patches += [rng.choice(data_b[k]) for k in rng.sample(sorted(data_b),2)]
        inputs,labels,band = [torch.from_numpy(np.stack(block)).to(device) for block in zip(*patches)]
        inputs = model_input(inputs.permute(0,3,1,2))
        logits = model(inputs)[:,0]
        target = (labels==255).float()
        weights = (band&(labels!=128)) * torch.where(target!=inputs[:,3],2.5,1.0)
        terms = F.binary_cross_entropy_with_logits(logits,target,reduction="none")
        loss = (terms*weights).sum()/weights.sum().clamp_min(1)
        optimizer.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(),1,error_if_nonfinite=True)
        optimizer.step()
        losses.append(float(loss.detach()))
        if (step+1)%256==0:
            print(f"{step+1}/{plan['steps']} loss={sum(losses[-256:])/256:.4f}",flush=True)
    model.eval()
    del data_a,data_b,optimizer
    checkpoint = assets/"refiner.pt"
    torch.save({"model":model.state_dict(),"steps":plan["steps"]},checkpoint)
    shape = (6959,4639)
    case = plan["diagnostic"]
    raw = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
    seed = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
    region = bounding_crop(seed)
    with torch.inference_mode():
        first=predict(predictor,raw[region],seed[region])
    diag=refine(model,raw[region],seed[region],first,device,budget)
    cards=["<h2>6V1A9539 &middot; diagnostic</h2><section>"
           +panel(assets,"9539",raw[region],{"Trac&eacute;":seed[region],"SAM global":first,**diag})+"</section>"]
    records=[]
    for row in compare:
        budget()
        rgb,labels = read_object([row])
        guide = raster(row)
        crop = bounding_crop(guide)
        with torch.inference_mode():
            first=predict(predictor,rgb[crop],guide[crop])
        global_mask=guide.copy()
        global_mask[crop]=first
        baseline=quality(guide,labels)
        orig=quality(global_mask,labels)
        original=witness[row["object_id"],row["guide"]]["variants"]["mask_points"]
        if any(orig[k]!=original[k] for k in orig):
            raise ValueError("Frozen SAM proposal changed")
        changed=refine(model,rgb[crop],guide[crop],first,device,budget)
        variants={"global":orig}
        for name,mask in changed.items():
            full=guide.copy()
            full[crop]=mask
            variants[name]=quality(full,labels)
        for scores in variants.values():
            scores["reduction"]=improvement(baseline,scores)
        identity=Path(row["image"]).name
        records.append({"image":identity,"object_id":row["object_id"],"guide":row["guide"],
                        "baseline":baseline,"variants":variants,"truth_sha256":row["truth_sha256"],
                        "gesture_sha256":row["gesture_mask_sha256"]})
        cards.append(f"<h2>{identity} &middot; {row['guide']}</h2><section>"
                     +panel(assets,f"{row['object_id']}-{row['guide']}",rgb[crop],
                            {"Trac&eacute;":guide[crop],"SAM global":first,**changed,"R&eacute;f&eacute;rence":labels[crop]==255})
                     +"</section>")
        print(f"{len(records)}/{len(compare)} {identity} {row['guide']}",flush=True)
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>IPR &middot; Recalage appris</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>Recalage appris d’une proposition globale</h1>'
        +''.join(cards)+'</html>',encoding="utf-8")
    summary={}
    for method in records[0]["variants"]:
        for key in ("all","trace","paint"):
            values=[r["variants"][method]["reduction"] for r in records if key=="all" or r["guide"]==key]
            scores=[v for v in values if v is not None]
            summary.setdefault(method,{})[key]={"median_error_reduction":median(scores),
                                               "gestures_85":sum(v>=.85 for v in scores),
                                               "regressions":sum(v<0 for v in scores)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(path),"checkpoint_sha256":sha256(checkpoint),
                       "synthetic_training":proof_a,"real_training":proof_b,"losses":losses,
                       "records":records,"summary":summary,"blind_set_opened":False,
                       "seconds":monotonic()-begin})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
