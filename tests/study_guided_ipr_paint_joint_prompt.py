"""Compare the raster gesture with a joint raster and stroke-point prompt."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image
import psutil
import torch
from sam2.build_sam import build_sam2
from sam2.sam2_image_predictor import SAM2ImagePredictor

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from evaluate_guided_cutout_independent import measure
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_davis_human_paint import sample_stroke_points
from study_guided_sam_mask import prompts


def points_for(entries, guide, label, limit):
    height,width=guide.shape
    want=label==255
    paths=[]
    for entry in entries:
        if entry["kind"]!="brush" or entry["label"]!=label:
            continue
        path=[]
        for x,y in entry["points"]:
            if guide[round(y*(height-1)),round(x*(width-1))]==want:
                path.append((x,y))
        if path:
            paths.append({"path":path})
    return sample_stroke_points(paths,(width,height),limit) if paths else np.empty((0,2),np.float32)


def predict(predictor,rgb,guide,entries):
    height,width=guide.shape
    image, coarse, box = prompts(rgb,guide)
    left,top,right,bottom = box
    scale=np.array([(right-left-1)/max(width-1,1),(bottom-top-1)/max(height-1,1)],np.float32)
    origin=np.array([left,top],dtype=np.float32)
    positive=points_for(entries,guide,255,4)*scale+origin
    negative=points_for(entries,guide,0,2)*scale+origin
    if len(positive)==0:
        raise ValueError("No surviving positive paint point")
    predictor.set_image(image)
    try:
        out={}
        for key, mask, other in (
            ("weak_points",coarse*.25,negative[:0]),
            ("weak_points_eraser",coarse*.25,negative),
            ("strong_points_eraser",coarse,negative),
        ):
            coordinates=np.concatenate((positive,other))
            labels=np.concatenate((np.ones(len(positive),dtype=np.int32),np.zeros(len(other),dtype=np.int32)))
            logits,scores,_=predictor.predict(mask_input=mask,point_coords=coordinates,point_labels=labels,
                                               multimask_output=False,return_logits=True)
            if not np.isfinite(logits).all() or not np.isfinite(scores).all():
                raise ValueError("Nonfinite score from SAM")
            values=Image.fromarray(logits[0]).crop(box).resize((width,height),Image.Resampling.BILINEAR)
            out[key]=np.asarray(values)>0
        return out,len(positive),len(negative)
    finally:
        predictor.reset_predictor()


def run():
    root=Path("docs/validation/raw")
    plan_path=root/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    previous=root/"b5-guided-sam-weak-native-result-v001-20261126T132332Z.json"
    plan=read_json(plan_path)
    for file in (plan["large_weights"],plan["confirmation"],plan["historical"]):
        if sha256(file)!=plan["hashes"][file]:
            raise ValueError("Known development input changed")
    baseline=read_json(previous)["records"]
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    process,start=psutil.Process(),monotonic()
    def guard():
        if monotonic()-start>900 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3:
            raise RuntimeError("Trial exceeded time or memory budget")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    network=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device="cuda",apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(network,max_hole_area=0,max_sprinkle_area=0)
    records={}
    with torch.inference_mode():
        for group,rows in groups.items():
            records[group]=[]
            canonical={(r["object_id"],r["guide"]):r for r in baseline[group]}
            for row in rows:
                if row["guide"]!="paint":
                    continue
                guard()
                known=canonical[row["object_id"],"paint"]
                if (row["truth_sha256"],row["gesture_mask_sha256"])!=(known["truth_sha256"],known["gesture_sha256"]):
                    raise ValueError("Reference or gesture identity changed")
                rgb,truth=read_object([row])
                guide=raster(row)
                masks,positives,negatives=predict(predictor,rgb,guide,row["entries"])
                variants={name:measure(guide,truth,mask) for name,mask in masks.items()}
                records[group].append({"object_id":row["object_id"],"image":Path(row["image"]).name,
                                        "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                                        "points_positive":positives,"points_negative":negatives,
                                        "initial":known["before"],"guarded_mask_prompt":known["variants"]["native_guarded"],
                                        "weak_single":known["variants"]["weak_single"],
                                        **variants})
                assert all(v["initial"]==known["before"] for v in variants.values())
                print(group,records[group][-1]["image"],{k:round(v["error_reduction"],4) for k,v in variants.items()},flush=True)
    summary={}
    for group,rows in records.items():
        total=sum(sum(r["initial"].values()) for r in rows)
        results={name:[r[name]["result"] for r in rows] for name in ("weak_points","weak_points_eraser","strong_points_eraser")}
        for witness in ("weak_single","guarded_mask_prompt"):
            results[witness]=[r[witness] for r in rows]
        summary[group]={}
        for name,rr in results.items():
            fp=sum(r["false_added"] for r in rr)
            fn=sum(r["missing"] for r in rr)
            summary[group][name]={"pooled":1-(fp+fn)/total,"fp":fp,"fn":fn,
                                  "regressions":sum(r["false_added"]+r["missing"]>sum(row["initial"].values()) for r,row in zip(rr,rows,strict=True)),
                                  "at_85":sum((r["false_added"]+r["missing"])*100<=15*sum(row["initial"].values()) for r,row in zip(rr,rows,strict=True))}
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=root/f"b5-guided-ipr-paint-joint-point-mask-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),
                       "baseline_sha256":sha256(previous),"point_sampler_sha256":sha256("tests/study_guided_davis_human_paint.py"),
                       "weights_sha256":plan["hashes"][plan["large_weights"]],"records":records,"summary":summary,
                       "independent_lot_opened":False,"seconds":monotonic()-start})
    print(output,summary,flush=True)


if __name__=="__main__":
    run()
