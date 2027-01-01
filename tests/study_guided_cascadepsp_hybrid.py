"""Use the SAM object proposal as CascadePSP input and delimit its native edits."""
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
from study_guided_cascadepsp import refine, upstream
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def combine(original, refined, radii):
    masks = {"sam_tiled":original,"cascade_full":refined}
    for radius in radii:
        boundary = dilate(original,radius) & dilate(~original,radius)
        masks[f"cascade_{radius}px"] = np.where(boundary,refined,original)
    return masks


def summary(records):
    merged = {}
    for name in records[0]["variants"]:
        results = [r["variants"][name] for r in records]
        scores = [r["reduction"] for r in results if r["reduction"] is not None]
        fine = [r["detail"]["thin_retained"]/r["detail"]["thin_total"] for r in results if r["detail"]["thin_total"]]
        paired = [row["variants"][name]["reduction"]-row["variants"]["sam_tiled"]["reduction"]
                  for row in records if row["variants"][name]["reduction"] is not None]
        merged[name] = {"median_reduction":median(scores),"gestures_at_85":sum(x>=.85 for x in scores),
                        "regressions":sum(x<0 for x in scores),"thin_retained_median":median(fine),
                        "paired_median_delta":median(paired),"losses_vs_sam":sum(x<0 for x in paired)}
    return merged


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for file,digest in plan["hashes"].items():
        if sha256(file) != digest:
            raise ValueError(f"Frozen input changed: {file}")
    begin,process = monotonic(),psutil.Process()
    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False

    def budget():
        if monotonic()-begin > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Hybrid trial exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.max_memory_allocated() > 5*1024**3:
            raise MemoryError("Hybrid trial exceeded process budget")

    torch.cuda.reset_peak_memory_stats()
    network = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",plan["sam_weights"],device=device,
                         apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(network,max_hole_area=0,max_sprinkle_area=0)
    Module,global_pass,local_pass = upstream(Path(plan["package"]))
    state = torch.load(plan["weights"],map_location="cpu",weights_only=True)
    model = Module()
    model.load_state_dict({key.removeprefix("module."):value for key,value in state.items()},strict=True)
    del state
    model.eval().to(device)
    model.register_forward_pre_hook(lambda _module,_args: budget())

    def candidate(rgb, guide):
        area = bounding_crop(guide)
        image,initial = rgb[area],guide[area]
        proposed = predict(predictor,image,initial)
        if proposed is None:
            raise ValueError("Missing SAM proposal")
        seed = fuse(image,proposed,predictor,budget)[0]["tiles_majority"]
        # Keep the direct-gesture interface and use only its full-resolution output.
        passes = dict(refine(image,seed,model,global_pass,local_pass,device,plan["side"]))
        return area,combine(seed,passes["global_local"],plan["radii"])

    base = read_json(Path(plan["sam_baseline"]))
    expected = {(r["object_id"],r["guide"]):r["variants"]["tiled"] for r in base["records"]}
    rows = load_cases(read_json(Path(plan["confirmation"])))
    records,last = [],None
    assets = Path(plan["assets"])
    assets.mkdir(parents=True,exist_ok=False)
    with torch.inference_mode():
        for row in rows:
            budget()
            if row["object_id"] != last:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            area,variants = candidate(rgb,guide)
            features = reference_features(truth,guide)
            initial = quality(guide,truth)
            report = {}
            for name,mask in variants.items():
                full = guide.copy()
                full[area] = mask
                counts = quality(full,truth)
                if name=="sam_tiled" and any(v!=expected[row["object_id"],row["guide"]][k] for k,v in counts.items()):
                    raise ValueError("Tiled baseline changed")
                report[name] = {**counts,"reduction":improvement(initial,counts),
                                "detail":boundary_scores(full,features)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                            "baseline":initial,"variants":report})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb,truth,guide,full,features,variants
        case = plan["diagnostic"]
        shape = (6959,4639)
        rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area,variants = candidate(rgb,guide)
        x,y,_,_ = case["view"]
        fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
        crop = np.s_[y+fy0:y+fy1,x+fx0:x+fx1]
        dy,dx = area[0].start,area[1].start
        focus = np.s_[crop[0].start-dy:crop[0].stop-dy,crop[1].start-dx:crop[1].stop-dx]
        with Image.open(plan["draft"]) as image:
            truth = np.asarray(image)[fy0:fy1,fx0:fx1]
        initial = guide[crop]
        missing = (truth==255) & ~initial
        photo = ImageEnhance.Brightness(Image.fromarray(rgb[crop])).enhance(1.65)
        grey = photo.convert("L").convert("RGB")
        arm,figures = {},[]
        for name, mask in variants.items():
            mask = mask[focus]
            arm[name] = {"missing_recovered":int((mask&missing).sum()),
                         "background_added":int((mask&~initial&(truth==0)).sum())}
            Image.composite(photo,grey,Image.fromarray(mask).convert("L")).save(assets/f"{name}.png")
            figures.append(f'<figure><figcaption>{name}</figcaption><img src="{name}.png"></figure>')
        (assets/"index.html").write_text(
            '<!doctype html><html lang="fr"><meta charset="utf-8"><title>6V1A9539 · Raffinement</title>'
            '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
            'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px}'
            'figure{margin:0}img{width:100%}</style><h1>6V1A9539 · Bas du bras</h1>'
            '<p>Rendu éclairci pour la lecture sur la même vue. Référence provisoire.</p><section>'
            + "".join(figures) + "</section></html>",encoding="utf-8")
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary(records),
                       "arm":{"reference_reviewed":False,"missing":int(missing.sum()),"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-begin,
                       "peak_cuda_bytes":torch.cuda.max_memory_allocated()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
