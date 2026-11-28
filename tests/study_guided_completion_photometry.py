"""Compare fixed diagnostic tone views while keeping refinement and masks paired."""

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

from analysis.render import RenderServer
from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from guided_cutout_cnn import GuidedCutout
from guided_cutout_completion import REACH, complete, connected_growth, native_refine, probabilities
from guided_completion_photometry import VIEWS, decode_srgb, encode_view, rec2020_to_linear_srgb
from guided_completion_regional import verify_regional
from guided_completion_tonal_edges import EDGE_VIEWS, run_tonal_edges
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_cutout_completion import examples, score
from study_guided_completion_segment_gate import case_crop


def run_views(model, linear, neutral, guide, probe, device, threshold, budget):
    for name in VIEWS:
        budget()
        pixels = neutral if name=="neutral" else encode_view(linear,name)
        confidence = probabilities(model,pixels,guide,device,budget)
        coarse = complete(confidence,guide,threshold)
        refined = native_refine(probe,neutral,coarse)
        scope = dilate(coarse & ~guide,12)
        fine = connected_growth(guide,np.where(scope,refined,coarse)&dilate(guide,REACH))
        vetted = verify_regional(neutral,guide,fine,confidence)["regional_veto"]
        yield name,pixels,confidence,vetted


def diagnostic(plan, model, probe, device, budget):
    case = plan["diagnostic"]
    x0,y0,x1,y1 = case["crop"]
    vx0,vy0,vx1,vy1 = case["view"]
    view = np.s_[vy0-y0:vy1-y0,vx0-x0:vx1-x0]
    with RenderServer(plan["render_server"]) as server:
        rec2020, header = server.working_rgb(plan["raw"],[x0,y0,x1-x0,y1-y0],
                                             lens_correction=True,profile=plan["dcp"])
    shape = (header["source_height"],header["source_width"])
    if shape!=(6959,4639) or not np.isfinite(rec2020).all():
        raise ValueError("RAW working image is not aligned or finite")
    guide = np.memmap(case["guide"],mode="r",dtype=np.bool_,shape=shape)[y0:y1,x0:x1]
    neutral = np.memmap(case["rgb"],mode="r",dtype=np.uint8,shape=(*shape,3))[y0:y1,x0:x1]
    linear = rec2020_to_linear_srgb(rec2020)
    neutral_float = encode_view(linear,"neutral")
    historical_delta = np.abs(neutral_float.astype(np.int16)-neutral)
    draft = np.asarray(Image.open(plan["draft"]))
    fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
    focus = np.s_[fy0:fy1,fx0:fx1]
    provisional = (draft[focus]==255)&~guide[view][focus]
    far = provisional & ~dilate(guide,24)[view][focus]
    evidence = {"source_declaration":header["declaration"],"linear_rgb_sha256":sha256_bytes(rec2020),
                "different_neutral_samples":int((historical_delta>0).sum()),
                "neutral_mean_abs_difference_codes":float(historical_delta.mean()),
                "neutral_samples_above_one_code":int((historical_delta>1).sum()),
                "reference_reviewed":False,"draft_focus_total_missed":int(provisional.sum()),"views":{}}
    assets = Path(plan["assets"])
    labels = {"neutral":"Neutre", "exposure":"+1,5 IL", "shadows":"Ombres relev&eacute;es",
              "black_level":"Niveau de noir relev&eacute;", "agreement":"Accord des deux vues dans les ombres"}
    photos, results = [], []
    observed = Image.fromarray(neutral_float[view][focus])
    gray = observed.convert("L").convert("RGB")
    runner = run_tonal_edges if plan.get("edge_only") else run_views
    base_mask = None
    for name,pixels,conf,mask in runner(model,linear,neutral_float,guide,probe,device,plan["threshold"],budget):
        evidence["views"][name] = {
            "draft_focus_proposed":int((provisional&(conf[view][focus]>=plan["threshold"])).sum()),
            "draft_focus_recovered":int((provisional&mask[view][focus]).sum()),
            "draft_focus_far_recovered":int((far&mask[view][focus]).sum()),
            "focus_total_additions":int((mask[view][focus]&~guide[view][focus]).sum()),
            "clipped_codes_in_focus":int(((pixels[view][focus]==0)|(pixels[view][focus]==255)).sum()),
        }
        local_mask = mask[view][focus]
        if base_mask is None:
            base_mask = local_mask.copy()
        if name!="agreement":
            Image.fromarray(pixels[view][focus]).save(assets/f"{name}-input.png")
            photos.append(f'<figure><figcaption>{labels[name]}</figcaption><img src="{name}-input.png"></figure>')
        local = Image.fromarray(local_mask).convert("L")
        Image.composite(observed,gray,local).save(assets/f"{name}-mask.png")
        results.append(f'<figure><figcaption>{labels[name]}</figcaption><img src="{name}-mask.png"></figure>')
        if plan.get("edge_only") and name!="neutral":
            difference = np.asarray(gray).copy()
            difference[local_mask & ~base_mask] = (0,224,242)
            difference[base_mask & ~local_mask] = (255,68,185)
            Image.fromarray(difference).save(assets/f"{name}-delta.png")
            results.append(f'<figure><figcaption>{labels[name]} &middot; &eacute;cart au neutre</figcaption>'
                           f'<img src="{name}-delta.png"></figure>')
    input_title = "Vues utilis&eacute;es pour le recalage" if plan.get("edge_only") else "Vues utilis&eacute;es par le mod&egrave;le"
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>6V1A9539 &middot; Variantes tonales</title>'
        '<style>body{font:16px system-ui;background:#222830;color:#eee;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:16px}'
        'figure{margin:0}img{width:100%}</style><h1>6V1A9539 &middot; Bord sous le bras</h1>'
        '<h2>'+input_title+'</h2><section>'+''.join(photos)+'</section>'
        '<p>Cyan pour les ajouts, rose pour les retraits sur les cartes de diff&eacute;rence.</p>'
        '<h2>Masques affich&eacute;s sur le m&ecirc;me rendu neutre</h2><section>'
        +''.join(results)+'</section></html>',encoding="utf-8")
    return evidence


def sha256_bytes(pixels):
    from hashlib import sha256 as digest
    return digest(memoryview(pixels).cast("B")).hexdigest()


def test_crop(model, rgb, guide, target, plan, probe, device, budget):
    linear = decode_srgb(rgb)
    far = (target==255)&~dilate(guide,24)&dilate(guide,REACH)
    runner = run_tonal_edges if plan.get("edge_only") else run_views
    return {name:score(mask,guide,target,far) for name,_,_,mask
            in runner(model,linear,rgb,guide,probe,device,plan["threshold"],budget)}


def summarize(rows):
    summary = {}
    for mode in rows[0]["scores"]:
        values = [row["scores"][mode] for row in rows]
        totals = {k:sum(value[k] for value in values) for k in values[0]}
        ratios = [value["far_recovered"]/value["far_missing"] for value in values if value["far_missing"]]
        totals["median_far_recovery"] = median(ratios) if ratios else None
        totals["addition_precision"] = totals["true_added"]/max(1,totals["true_added"]+totals["false_added"])
        summary[mode] = totals
    return summary


def run(path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(path)
    for file,digest in plan["hashes"].items():
        if sha256(file)!=digest:
            raise ValueError(f"Frozen analysis input changed: {file}")
    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.use_deterministic_algorithms(True)
    model = GuidedCutout()
    model.load_state_dict(torch.load(plan["model"],map_location="cpu",weights_only=True)["model"])
    model.to(device).eval()
    probe = Path(plan["probe"]).resolve()
    start, process = monotonic(), psutil.Process()

    def budget():
        if psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4*1024**3:
            raise MemoryError("Photometric replay exceeded its RAM budget")
        if torch.cuda.memory_allocated() > 4*1024**3 or monotonic()-start > plan["max_seconds"]:
            raise RuntimeError("Photometric replay exceeded its GPU memory or time budget")

    Path(plan["assets"]).mkdir(parents=True,exist_ok=False)
    diag = diagnostic(plan,model,probe,device,budget)
    print("RAW diagnostic ready",flush=True)
    cases = load_cases(read_json(Path(plan["confirmation"])))
    groups = {}
    for row in cases:
        groups.setdefault(row["object_id"],[]).append(row)
    real, controlled = [], []
    rng = random.Random(plan["validation_seed"])
    for group in groups.values():
        rgb, labels = read_object(group)
        for row in group:
            guide = raster(row)
            crop = case_crop(guide,REACH+128)
            scores = test_crop(model,rgb[crop],guide[crop],labels[crop],plan,probe,device,budget)
            real.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                         "gesture_sha256":row["gesture_mask_sha256"],"truth_sha256":row["truth_sha256"],
                         "scores":scores})
        trace = next(row for row in group if row["guide"]=="trace")
        for color,target,guide,origin,radius in examples(rgb,labels,rng,len(plan["test_radii"]),plan["test_radii"]):
            controlled.append({"image":Path(trace["image"]).name,"object_id":trace["object_id"],"origin":origin,
                               "radius":radius,"truth_sha256":trace["truth_sha256"],
                               "scores":test_crop(model,color,guide,target,plan,probe,device,budget)})
        print(f"{len(real)} real and {len(controlled)} controlled: {Path(trace['image']).name}",flush=True)
    if len(real)!=16 or len(controlled)!=24:
        raise ValueError("Photometric comparison is incomplete")
    real_stats, controlled_stats = summarize(real), summarize(controlled)
    criteria = plan["criteria"]
    real_neutral, control_neutral = real_stats["neutral"], controlled_stats["neutral"]
    decisions = {}
    modes = EDGE_VIEWS if plan.get("edge_only") else VIEWS
    for mode in modes[1:]:
        r,c = real_stats[mode],controlled_stats[mode]
        decisions[mode] = (
            r["far_recovered"] >= real_neutral["far_recovered"]+criteria["min_extra_far"]
            and r["false_added"] <= real_neutral["false_added"]
            and c["far_recovered"] >= criteria["min_controlled_retention"]*control_neutral["far_recovered"]
            and r["removed_original"]==0 and c["removed_original"]==0)
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(path),"real":real,"controlled":controlled,
                       "real_summary":real_stats,"controlled_summary":controlled_stats,
                       "numerical_gate":decisions,"diagnostic_9539":diag,
                       "training_run":False,"seconds":monotonic()-start,
                       "peak_ram_bytes":getattr(process.memory_info(),"peak_wset",None)})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
