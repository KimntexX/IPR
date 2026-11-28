"""Evaluate frozen guided proposal on human-painted DAVIS first interactions."""
import argparse
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic
from zipfile import ZipFile
import json

import numpy as np
from PIL import Image, ImageDraw
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_independent import candidate_mask,measure
from prepare_guided_cutout import read_json


def rasterize(strokes, shape):
    """Map normalized coordinates to pixels using a fixed 7-pixel brush."""
    canvas = Image.new("1",shape)
    painter = ImageDraw.Draw(canvas)
    for s in strokes:
        points=[(round(x*(shape[0]-1)),round(y*(shape[1]-1))) for x,y in s["path"]]
        if not points: continue
        if len(points)>1:
            painter.line(points,fill=1,width=7,joint="curve")
        for x,y in (points[0],points[-1]):
            painter.ellipse((x-3,y-3,x+3,y+3),fill=1)
    return np.asarray(canvas)


def sample_stroke_points(strokes, shape, limit):
    width, height = shape
    points=np.asarray([(round(x*(width-1)), round(y*(height-1)))
                       for stroke in strokes for x,y in stroke["path"]], dtype=np.float32)
    if len(points)==0:
        raise ValueError("A positive stroke is required")
    points=np.unique(points,axis=0)
    index=int(np.argmin(((points-points.mean(axis=0))**2).sum(axis=1)))
    distances=np.full(len(points),np.inf,dtype=np.float32)
    selected=[]
    for _ in range(min(limit,len(points))):
        selected.append(points[index])
        distances=np.minimum(distances,((points-points[index])**2).sum(axis=1))
        index=int(distances.argmax())
    return np.asarray(selected,dtype=np.float32)


def point_masks(predictor, rgb, guide, strokes):
    predictor.set_image(rgb)
    try:
        proposals={}
        for count in (1,4):
            points=sample_stroke_points(strokes,rgb.shape[1::-1],count)
            logits,scores,_=predictor.predict(point_coords=points,point_labels=np.ones(len(points),dtype=np.int32),
                                               multimask_output=True,return_logits=True)
            if not np.isfinite(scores).all() or not np.isfinite(logits).all():
                raise ValueError("Nonfinite SAM proposal")
            masks=logits>0
            coverage=(masks & guide).sum(axis=(1,2))/guide.sum()
            proposals[f"points_{count}"]=masks[int(scores.argmax())]
            eligible=np.flatnonzero(coverage>=.90)
            if len(eligible):
                proposals[f"points_{count}_paint90"]=masks[eligible[int(scores[eligible].argmax())]]
            else:
                proposals[f"points_{count}_paint90"]=masks[int(scores.argmax())]
        return proposals
    finally:
        predictor.reset_predictor()


def run(folder, *, confirmation=False):
    root=Path("build-patch_detection")
    package=root/"davis-interactive-scribbles-trainval.zip"
    plan_path=max(root.glob("independent-qualification-preflight-*.json"))
    plan=read_json(plan_path)
    hashes={Path(p).resolve():digest for p,digest in plan["hashes"].items()}
    stages=("large","tiny")
    weights={"large":plan["large_weights"],"tiny":plan["weights"]}
    start,process=monotonic(),psutil.Process()
    def guard():
        if monotonic()-start>400 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise RuntimeError("DAVIS trial exceeded time or RAM budget")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    predictors={}
    for stage,letter in (("tiny","t"),("large","l")):
        path=weights[stage]
        if sha256(path)!=hashes[Path(path).resolve()]:
            raise ValueError("Frozen weights differ")
        model=build_sam2(f"configs/sam2.1/sam2.1_hiera_{letter}.yaml",path,device="cuda",
                         apply_postprocessing=False).eval()
        predictors[stage]=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    records=[]
    with ZipFile(package) as archive, torch.inference_mode():
        for record in read_json(folder/"inventory.json")["records"]:
            guard()
            name=record["sequence"]
            frame=record["frame"]
            doc=json.loads(archive.read(f"DAVIS/Scribbles/{name}/001.json"))
            strokes=defaultdict(list)
            for s in doc["scribbles"][frame]:
                strokes[s["object_id"]].append(s)
            photo,mask=folder/f"{name}.jpg",folder/f"{name}.png"
            with Image.open(photo) as img,Image.open(mask) as labels:
                rgb,lbl=np.array(img.convert("RGB")),np.array(labels)
            for target in record["drawn_object_ids"]:
                truth=np.where(lbl==255,128,np.where(lbl==target,255,0)).astype(np.uint8)
                guide=rasterize(strokes[target],record["dimensions"])
                prediction=candidate_mask(plan["candidate"],stages,predictors,rgb,guide,guard)
                prompts = point_masks(predictors["large"],rgb,guide,strokes[target])
                if confirmation:
                    prompts = {"points_4":prompts["points_4"]}
                variants={"mask_prompt":prediction,**prompts}
                measurements={k:measure(guide,truth,m) for k,m in variants.items()}
                records.append({"sequence":name,"frame":frame,"object_id":target,"source_sha256":sha256(photo),
                                "labels_sha256":sha256(mask),"painted_pixels":int(guide.sum()),"variants":measurements})
                print(name,target,{v:r["error_reduction"] for v,r in measurements.items()},flush=True)
    summary={}
    for variant in records[0]["variants"]:
        rows=[r["variants"][variant] for r in records]
        total=lambda key:sum(r[key]["false_added"]+r[key]["missing"] for r in rows)
        summary[variant]={"pooled_error_reduction":1-total("result")/total("initial"),
                          "number_at_85":sum(r["error_reduction"]>=.85 for r in rows),
                          "regressions":sum(r["error_reduction"]<0 for r in rows),
                          "result_fp":sum(r["result"]["false_added"] for r in rows),
                          "result_fn":sum(r["result"]["missing"] for r in rows),
                          "thin_retained":sum(r["result_details"]["thin_retained"] for r in rows),
                          "thin_total":sum(r["result_details"]["thin_total"] for r in rows)}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    phase = "confirmation" if confirmation else "development"
    path=Path("docs/validation/raw")/f"b5-guided-davis-point-{phase}-v001-{stamp}.json"
    write_json(path,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                     "input_gesture_archive_sha256":sha256(package),"plan_sha256":sha256(plan_path),
                     "source":"https://davischallenge.org/davis2017/code.html",
                     "protocol":"Eight named sequences fixed before inference, first annotator, positive strokes only, 7px brush. Compare mask prompt to SAM Large point-only, 1 or 4 farthest points, optional 90% brush coverage filtering.",
                     "role":"Public external paint-only stress test, outside the IPR qualification lot",
                     "candidate":plan["candidate"],"phase":phase,"coverage":{"sequences":8,"gesture":"paint","resolution":"480p"},
                     "records":records,"summary":summary,"seconds":monotonic()-start})
    print(path,summary,flush=True)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--confirmation",action="store_true")
    args=parser.parse_args()
    run(args.folder,confirmation=args.confirmation)
