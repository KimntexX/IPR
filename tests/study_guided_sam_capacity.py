"""Compare official SAM 2.1 Tiny and Large with unchanged prompts and geometry."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch
from PIL import Image, ImageEnhance

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    start,process=monotonic(),psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("SAM capacity study exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("SAM capacity study exceeded process memory budget")

    model=build_sam2("configs/sam2.1/sam2.1_hiera_l.yaml",plan["large_weights"],device="cuda",
                     apply_postprocessing=False).eval()
    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)

    def candidates(rgb,guide):
        whole=predict(predictor,rgb,guide)
        if whole is None:
            raise ValueError("Missing Large whole-object mask")
        return {"large_global":whole,"large_tiled":fuse(rgb,whole,predictor,budget)[0]["tiles_majority"]}

    anchor=read_json(Path(plan["tiny_result"]))
    witnesses={(r["object_id"],r["guide"]):r["variants"] for r in anchor["records"]}
    joint=read_json(Path(plan["joint_result"]))
    caches={(r["object_id"],r["guide"]):r for r in joint["records"]}
    rows=load_cases(read_json(Path(plan["confirmation"])))
    assets=Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)
    records,last=[],None
    with torch.inference_mode():
        for row in rows:
            budget()
            if row["object_id"]!=last:
                rgb,truth=read_object([row])
                last=row["object_id"]
            key=(row["object_id"],row["guide"])
            guide=raster(row)
            area=bounding_crop(guide)
            arm=candidates(rgb[area],guide[area])
            cache=caches[key]
            if sha256(cache["mask_cache"])!=cache["mask_cache_sha256"]:
                raise ValueError("Tiny mask cache changed")
            with np.load(cache["mask_cache"],allow_pickle=False) as saved:
                shape=tuple(saved["shape"])
                expected_area=(area[0].start,area[0].stop,area[1].start,area[1].stop)
                if tuple(saved["area"])!=expected_area or shape!=guide[area].shape:
                    raise ValueError("Tiny and Large crops differ")
                for name in ("global","tiles_majority"):
                    arm[f"tiny_{name}"]=np.unpackbits(saved[f"sam_{name}"],count=np.prod(shape)).reshape(shape).astype(bool)
            metrics={}
            initial=quality(guide,truth)
            feature=reference_features(truth,guide)
            for name,m in arm.items():
                full=guide.copy()
                full[area]=m
                count=quality(full,truth)
                if name.startswith("tiny_") and any(witnesses[key][name[5:]][k]!=v for k,v in count.items()):
                    raise ValueError("Tiny mask differs from recorded experiment")
                metrics[name]={**count,"detail":boundary_scores(full,feature),"reduction":improvement(initial,count)}
            target=assets/f"{row['object_id']}-{row['guide']}.npz"
            np.savez_compressed(target,area=expected_area,shape=shape,
                                **{name:np.packbits(mask) for name,mask in arm.items() if name.startswith("large_")})
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "category":row["category"],"baseline":initial,"variants":metrics,
                            "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                            "mask_cache":str(target),"mask_cache_sha256":sha256(target)})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb,truth,guide,full,arm,feature
        case=plan["diagnostic"]
        shape=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area=bounding_crop(guide)
        arm=candidates(rgb[area],guide[area])
        vx,vy,_,_=case["view"]
        lx,ly,rx,ry=plan["arm_focus_xyxy"]
        dy,dx=area[0].start,area[1].start
        crop=np.s_[vy+ly:vy+ry,vx+lx:vx+rx]
        focus=np.s_[crop[0].start-dy:crop[0].stop-dy,crop[1].start-dx:crop[1].stop-dx]
        with Image.open(plan["draft"]) as image:
            truth=np.asarray(image)[ly:ry,lx:rx]
        photo=ImageEnhance.Brightness(Image.fromarray(rgb[crop])).enhance(1.65)
        grey=photo.convert("L").convert("RGB")
        initial=guide[crop]
        missing=(truth==255)&~initial
        arm_proof={}
        figures=[]
        for name,predicted in {"trace":initial,**{k:v[focus] for k,v in arm.items()}}.items():
            arm_proof[name]={"missing_recovered":int((predicted&missing).sum()),
                             "background_added":int((predicted&~initial&(truth==0)).sum())}
            Image.composite(photo,grey,Image.fromarray(predicted).convert("L")).save(assets/f"{name}.png")
            figures.append(f'<figure><figcaption>{name}</figcaption><img src="{name}.png"></figure>')
        (assets/"index.html").write_text(
            '<!doctype html><html lang="fr"><meta charset="utf-8"><title>6V1A9539 · SAM 2.1 Large</title>'
            '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
            'main{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px}'
            'figure{margin:0}img{width:100%}</style><h1>6V1A9539 · Bas du bras</h1>'
            '<p>Rendu éclairci pour le contrôle. Référence provisoire.</p><main>'
            +"".join(figures)+"</main></html>",encoding="utf-8")
    summary={}
    for name in records[0]["variants"]:
        metrics=[r["variants"][name] for r in records]
        scores=[r["reduction"] for r in metrics if r["reduction"] is not None]
        detail=[r["detail"]["thin_retained"]/r["detail"]["thin_total"] for r in metrics if r["detail"]["thin_total"]]
        summary[name]={"median_reduction":median(scores),"gestures_at_85":sum(x>=.85 for x in scores),
                       "regressions":sum(x<0 for x in scores),"thin_retained_median":median(detail)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"missing":int(missing.sum()),"variants":arm_proof},
                       "blind_set_opened":False,"seconds":monotonic()-start,
                       "peak_cuda_bytes":torch.cuda.max_memory_allocated()})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    arguments=parser.parse_args()
    run(arguments.plan,arguments.result)
