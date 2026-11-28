"""Evaluate native refinement of the frozen learned gesture adapter."""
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
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_inverse_prompt import broad
from study_guided_sam_cross_capacity import stored
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_local_reset import merge
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_prompt_adapter import GestureAdapter
from study_guided_sam_tiles import fuse, predict


def preserve_structure(mask, guide, enabled):
    if not enabled:
        return mask
    return (mask | ~dilate(~guide,64)) & dilate(guide,64)


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan=read_json(plan_path)
    for path,digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    process,start=psutil.Process(),monotonic()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False
    torch.backends.cudnn.allow_tf32=False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start>plan["max_seconds"] or psutil.virtual_memory().percent>=92:
            raise RuntimeError("Adapted tiles exceeded time or RAM budget")
        if process.memory_info().rss>4*1024**3 or torch.cuda.max_memory_allocated()>5*1024**3:
            raise MemoryError("Adapted tiles exceeded process budget")

    def model_for(letter,path):
        net=build_sam2(f"configs/sam2.1/sam2.1_hiera_{letter}.yaml",path,device="cuda",
                        apply_postprocessing=False).eval()
        return SAM2ImagePredictor(net,max_hole_area=0,max_sprinkle_area=0)

    large=model_for("l",plan["large_weights"])
    tiny=model_for("t",plan["tiny_weights"])
    adapter=GestureAdapter().to("cuda").eval()
    adapter.load_state_dict(torch.load(plan["checkpoint"],map_location="cpu",weights_only=True),strict=True)
    encoder=large.model.sam_prompt_encoder.mask_downscaling

    def adapted_whole(raw, guide):
        handle=encoder.register_forward_pre_hook(lambda _module,args:(adapter(args[0]),))
        try:
            mask=predict(large,raw,guide)
        finally:
            handle.remove()
        if mask is None:
            raise ValueError("Missing adapted whole-object proposal")
        return mask

    def predict_variants(raw, guide, original, whole_tiny, adaptive, protected):
        tiled=fuse(raw,adaptive,large,budget)[0]["tiles_majority"]
        local=fuse(raw,guide,tiny,budget)[0]["tiles_majority"]
        ordinary=merge(original,local,whole_tiny,guide,96)["dual_additions"]
        supported=merge(tiled,local,whole_tiny,guide,96)["dual_additions"]
        return {"official_tiled":original,"official_dual":ordinary,"adapted_tiled":tiled,
                "adapted_dual":supported,"adapted_guarded":preserve_structure(supported,guide,protected)}

    def index(path, limb="records"):
        return {(r["object_id"],r["guide"]):r for r in read_json(Path(path))[limb]}
    main_cache=index(plan["capacity_result"])
    tiny_cache=index(plan["joint_result"])
    local_cache=index(plan["local_reset_result"])
    fitted=read_json(Path(plan["adapter_result"]))
    weights_sha=sha256(plan["checkpoint"])
    if fitted["checkpoints"][str(plan["step"])]!=weights_sha:
        raise ValueError("Adapter differs from historical checkpoint")
    adapted_cache={(r["object_id"],r["guide"]):r for r in fitted["records"][str(plan["step"])]}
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
            key=(last,row["guide"])
            guide=raster(row)
            area=bounding_crop(guide)
            raw,gesture=rgb[area],guide[area]
            active,_=broad(guide)
            prior=quality(guide,truth)
            features=reference_features(truth,guide)
            initial=stored(main_cache[key],area,("large_tiled",))["large_tiled"]
            small=stored(tiny_cache[key],area,("sam_global",))["sam_global"]
            new=adapted_whole(raw,gesture)
            full=guide.copy()
            full[area]=new
            control=quality(full,truth)
            if any(adapted_cache[key]["scores"][k]!=v for k,v in control.items()):
                raise ValueError("Frozen global result changed")
            variants=predict_variants(raw,gesture,initial,small,new,active)
            scores={}
            for name,mask in variants.items():
                full[area]=mask
                metrics=quality(full,truth)
                source={"official_tiled":"large_tiled","official_dual":"dual_additions"}.get(name)
                if source and any(local_cache[key]["variants"][source][k]!=v for k,v in metrics.items()):
                    raise ValueError(f"Frozen native result changed: {name}")
                scores[name]={**metrics,"reduction":improvement(prior,metrics),
                              "detail":boundary_scores(full,features)}
            cache=assets/f"{last}-{row['guide']}.npz"
            np.savez_compressed(cache,area=(area[0].start,area[0].stop,area[1].start,area[1].stop),shape=gesture.shape,
                                **{name:np.packbits(mask) for name,mask in variants.items()})
            records.append({"image":Path(row["image"]).name,"object_id":last,"guide":row["guide"],
                            "baseline":prior,"variants":scores,"protected":active,"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"],"mask_cache":str(cache),"mask_cache_sha256":sha256(cache)})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb,truth,guide,full,features,raw,gesture,variants,initial,small,new
        case=plan["diagnostic"]
        shape=(6959,4639)
        rgb=np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide=np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area=bounding_crop(guide)
        raw,gesture=rgb[area],guide[area]
        official=predict(large,raw,gesture)
        small=predict(tiny,raw,gesture)
        if official is None or small is None:
            raise ValueError("Missing diagnostic whole proposal")
        native=fuse(raw,official,large,budget)[0]["tiles_majority"]
        variants=predict_variants(raw,gesture,native,small,adapted_whole(raw,gesture),broad(guide)[0])
        x,y,_,_=case["view"]
        x0,y0,x1,y1=plan["arm_focus_xyxy"]
        dy,dx=area[0].start,area[1].start
        crop=np.s_[y+y0:y+y1,x+x0:x+x1]
        focus=np.s_[y+y0-dy:y+y1-dy,x+x0-dx:x+x1-dx]
        with Image.open(plan["draft"]) as image:
            draft=np.asarray(image)[y0:y1,x0:x1]
        prior=gesture[focus]
        missed=(draft==255)&~prior
        photo=ImageEnhance.Brightness(Image.fromarray(rgb[crop])).enhance(1.65)
        grey=photo.convert("L").convert("RGB")
        arm,figures={},[]
        for name,mask in variants.items():
            patch=mask[focus]
            arm[name]={"missing_recovered":int((patch&missed).sum()),
                       "background_added":int((patch&~prior&(draft==0)).sum())}
            Image.composite(photo,grey,Image.fromarray(patch).convert("L")).save(assets/f"{name}.png")
            figures.append(f'<figure><figcaption>{name}</figcaption><img src="{name}.png"></figure>')
        (assets/"index.html").write_text(
            '<!doctype html><html lang="fr"><meta charset="utf-8"><title>6V1A9539 · Adaptateur et tuiles</title>'
            '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}main{display:grid;'
            'grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px}figure{margin:0}img{width:100%}</style>'
            '<h1>6V1A9539 · Adaptation puis affinage</h1><p>Rendu éclairci, masque de référence provisoire.</p><main>'
            +"".join(figures)+"</main></html>",encoding="utf-8")
    summary={}
    for name in records[0]["variants"]:
        scores=[r["variants"][name] for r in records]
        reductions=[r["reduction"] for r in scores if r["reduction"] is not None]
        fine=[r["detail"]["thin_retained"]/r["detail"]["thin_total"] for r in scores if r["detail"]["thin_total"]]
        summary[name]={"median_reduction":median(reductions),"gestures_at_85":sum(r>=.85 for r in reductions),
                       "regressions":sum(r<0 for r in reductions),"thin_median":median(fine)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"checkpoint_sha256":weights_sha,"records":records,
                       "summary":summary,"arm":{"reference_reviewed":False,"missing":int(missed.sum()),"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args=parser.parse_args()
    run(args.plan,args.result)
