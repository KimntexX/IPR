"""Refine the boundary of a whole-object SAM proposal with overlapping native crops."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
import html
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_mask import anchors, bounding_crop, improvement, panel, prompts, quality


def predict(predictor, rgb, guide):
    image, coarse, box = prompts(rgb,guide)
    coords,labels = anchors(coarse[0]>0)
    if not (np.any(labels==0) and np.any(labels==1)):
        return None
    predictor.set_image(image)
    generated,score,_ = predictor.predict(point_coords=coords,point_labels=labels,mask_input=coarse,
                                            multimask_output=False,return_logits=True)
    predictor.reset_predictor()
    if not np.isfinite(generated).all() or not np.isfinite(score).all():
        raise ValueError("Nonfinite SAM prediction")
    logits = Image.fromarray(generated[0]).crop(box).resize(guide.shape[::-1],Image.Resampling.BILINEAR)
    return np.asarray(logits)>0


def fuse(rgb, global_mask, predictor, guard, *, tile=640, stride=448, halo=128):
    h,w = global_mask.shape
    band = dilate(global_mask,96)&dilate(~global_mask,96)
    trusted = ~dilate(~global_mask,96)
    external = ~dilate(global_mask,96)
    count = np.zeros(global_mask.shape,np.uint8)
    foreground_votes = np.zeros_like(count)
    attempted = rejected = 0
    for y in range(0,h,stride):
        for x in range(0,w,stride):
            x1,y1 = min(w,x+tile),min(h,y+tile)
            center = np.s_[y:y1,x:x1]
            if not band[center].any():
                continue
            guard()
            left,top = max(0,x-halo),max(0,y-halo)
            region = np.s_[top:min(h,y1+halo),left:min(w,x1+halo)]
            current = global_mask[region]
            if min(current.sum(),current.size-current.sum())<256:
                continue
            attempted += 1
            mask = predict(predictor,rgb[region],current)
            if mask is None:
                rejected += 1
                continue
            patch = mask[y-top:y1-top,x-left:x1-left]
            checks = (trusted[center],external[center])
            if any(known.any() and np.mean((~patch if expected else patch)[known])>.05
                   for expected,known in zip((True,False),checks)):
                rejected += 1
                continue
            count[center] += band[center]
            foreground_votes[center] += band[center]&patch
    decided = count>0
    positive = 2*foreground_votes>count
    tied = 2*foreground_votes==count
    merged = np.where(decided & ~tied,positive,global_mask)
    strict = np.where((count>=2)&((foreground_votes==count)|(foreground_votes==0)),positive,global_mask)
    return {"tiles_majority":merged,"tiles_agreement":strict},{"attempted":attempted,"rejected":rejected}


def run(path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(path)
    for filename,digest in plan["hashes"].items():
        if sha256(filename)!=digest:
            raise ValueError(f"Frozen input changed: {filename}")
    rows = load_cases(read_json(Path(plan["confirmation"])))
    expected = read_json(Path(plan["baseline"]))["records"]
    witnesses = {(r["object_id"],r["guide"]):r for r in expected}
    start,process = monotonic(),psutil.Process()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("SAM tiles exceeded time or memory budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise MemoryError("SAM tiles exceeded process memory budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",plan["weights"],device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    assets = Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)
    records,figures = [],[]
    prior = None
    with torch.inference_mode():
        # Render the diagnostic first so that the visual result survives a long benchmark.
        case = plan["diagnostic"]
        shape = (6959,4639)
        raw = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        seed = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        region = bounding_crop(seed)
        local = predict(predictor,raw[region],seed[region])
        changed,diag = fuse(raw[region],local,predictor,budget,**plan["tiles"])
        figures.append("<h2>6V1A9539 &middot; diagnostic visuel</h2><section>"
                       +panel(assets,"9539",raw[region],{"Trac&eacute;":seed[region],"SAM global":local,**changed})
                       +"</section>")
        del local,changed,raw,seed
        print("Diagnostic rendered",flush=True)
        for row in rows:
            budget()
            if prior!=row["object_id"]:
                rgb,labels = read_object([row])
                prior = row["object_id"]
            guide = raster(row)
            region = bounding_crop(guide)
            image, mask = rgb[region],guide[region]
            result = predict(predictor,image,mask)
            if result is None:
                raise ValueError("Mask plus anchors could not make a global prediction")
            baseline = quality(guide,labels)
            global_full = guide.copy()
            global_full[region] = result
            witness = witnesses[row["object_id"],row["guide"]]
            original = quality(global_full,labels)
            if any(original[k]!=witness["variants"]["mask_points"][k] for k in original):
                raise ValueError("Global predictions became inconsistent with the frozen pilot")
            changed,counts = fuse(image,result,predictor,budget,**plan["tiles"])
            variant = {"global":original}
            for name,refined in changed.items():
                final = guide.copy()
                final[region] = refined
                variant[name] = quality(final,labels)
            for scores in variant.values():
                scores["reduction"] = improvement(baseline,scores)
            photo = Path(row["image"]).name
            records.append({"image":photo,"object_id":row["object_id"],"guide":row["guide"],
                            "category":row["category"],"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"],"baseline":baseline,
                            "variants":variant,"tiles":counts})
            figures.append("<h2>"+html.escape(photo)+" &middot; "+row["guide"]+"</h2><section>"
                           +panel(assets,f"{row['object_id']}-{row['guide']}",image,
                                  {"Trac&eacute;":mask,"SAM global":result,**changed,"R&eacute;f&eacute;rence":labels[region]==255})
                           +"</section>")
            print(f"{len(records)}/{len(rows)} {photo} {row['guide']}: {counts}",flush=True)
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>SAM et contours natifs</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>Recalage local sur une proposition globale</h1>'
        +''.join(figures)+'</html>',encoding="utf-8")
    grouped = defaultdict(list)
    for row in records:
        grouped["all"].append(row)
        grouped[row["guide"]].append(row)
    summary={}
    for name,cases in grouped.items():
        summary[name]={}
        for mode in cases[0]["variants"]:
            values=[r["variants"][mode] for r in cases]
            deltas=[v["reduction"] for v in values if v["reduction"] is not None]
            summary[name][mode]={"median_error_reduction":median(deltas),
                                 "gestures_85":sum(value>=.85 for value in deltas),
                                 "regressions":sum(value<0 for value in deltas)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(path),"records":records,"summary":summary,
                       "diagnostic_9539_tiles":diag,"blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
