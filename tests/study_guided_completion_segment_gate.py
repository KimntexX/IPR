"""Replay two trained completion models and verify their added segments."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
import random
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image, ImageEnhance
import psutil
import torch

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from guided_completion_continuity import verify_continuity
from guided_completion_corridor import repair_corridors
from guided_completion_outline import lift, outline_candidates
from guided_completion_regional import compare_regions, verify_regional
from guided_completion_segment_gate import verify_segments
from guided_cutout_cnn import GuidedCutout
from guided_cutout_completion import REACH, complete, connected_growth, native_refine, probabilities
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_cutout_completion import examples, score


def replay(model, rgb, guide, probe, threshold, device, budget, continuity_gap=None, corridor=None,
           regional=False, rescue=False, outline=None):
    confidence = probabilities(model,rgb,guide,device,budget)
    coarse = complete(confidence,guide,threshold)
    native = native_refine(probe,rgb,coarse)
    scope = dilate(coarse & ~guide,12)
    fine = connected_growth(guide,np.where(scope,native,coarse) & dilate(guide,REACH))
    verified = verify_segments(rgb,guide,fine)
    masks = {"coarse":coarse,"fine":fine,"verified":verified}
    if continuity_gap is not None:
        masks["continuity"] = verify_continuity(rgb,guide,fine,continuity_gap,verified)
    if corridor is not None:
        masks.update(repair_corridors(rgb,guide,fine,**corridor))
    if regional:
        masks.update(verify_regional(rgb,guide,fine,confidence,rescue))
    if outline is not None:
        regional_veto = masks["regional_veto"]
        filled = outline_candidates(guide,regional_veto,confidence,**outline)
        additions = filled & ~regional_veto
        extra = additions
        if additions.any():
            native = native_refine(probe,rgb,filled)
            extra = native & dilate(additions,8) & dilate(guide,REACH) & ~regional_veto
        masks["outline"] = connected_growth(regional_veto,extra)
        if extra.any():
            background,_,_ = compare_regions(rgb,guide,fine)
            extra = extra & ~lift(background,guide.shape)
        masks["outline_veto"] = connected_growth(regional_veto,extra)
    return confidence, masks


def case_crop(mask, margin):
    bounds = Image.fromarray(mask).getbbox()
    if bounds is None:
        raise ValueError("Empty frozen guide")
    x0,y0,x1,y1 = bounds
    h,w = mask.shape
    return np.s_[max(0,y0-margin):min(h,y1+margin),max(0,x0-margin):min(w,x1+margin)]


def diagnostic(plan, models, probe, threshold, device, budget):
    case = plan["diagnostic"]
    native_shape = (6959,4639)
    raw = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*native_shape,3))
    guides = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=native_shape)
    x0,y0,x1,y1 = case["crop"]
    rgb, guide = raw[y0:y1,x0:x1],guides[y0:y1,x0:x1]
    vx0,vy0,vx1,vy1 = case["view"]
    view = np.s_[vy0-y0:vy1-y0,vx0-x0:vx1-x0]
    label = np.asarray(Image.open(plan["draft"]))
    if label.shape != guide[view].shape:
        raise ValueError("Draft and focus rectangle are not aligned")
    fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
    focus = np.zeros(label.shape,bool)
    focus[fy0:fy1,fx0:fx1] = True
    near = dilate(guide,REACH)[view]
    missed = (label == 255) & ~guide[view] & focus
    evaluable = near & missed
    far = evaluable & ~dilate(guide,24)[view]
    records = {"draft_positive_omissions":int(missed.sum()),
               "draft_omissions_in_search":int(evaluable.sum()),
               "draft_omissions_beyond_24_in_search":int(far.sum()),
               "formal_score":False,"models":{}}
    image = ImageEnhance.Brightness(Image.fromarray(rgb[view])).enhance(1.65)
    grey = image.convert("L").convert("RGB")
    panels = []
    assets = Path(plan["assets"])

    def save(name, title, mask):
        preview = Image.composite(image, grey, Image.fromarray(mask).convert("L"))
        preview.thumbnail((1050,800))
        preview.save(assets/f"{name}.jpg",quality=94)
        panels.append(f'<figure><figcaption>{title}</figcaption><img src="{name}.jpg"></figure>')

    save("source","Photo éclaircie",np.ones(label.shape,bool))
    save("guide","Tracé utilisateur",guide[view])
    for name, model in models.items():
        budget()
        confidence, masks = replay(model,rgb,guide,probe,threshold,device,budget,
                                   plan.get("continuity_gap"),plan.get("corridor"),plan.get("regional",False),
                                   plan.get("rescue",False),plan.get("outline"))
        scores = confidence[view]
        evidence = {"draft_pixels_at_confidence":{str(t):int((evaluable & (scores >= t)).sum())
                                                  for t in (.5,.65,.8)}}
        for arm, mask in masks.items():
            addition = mask[view] & ~guide[view]
            evidence[arm] = {"draft_focus_recovered":int((addition & evaluable).sum()),
                             "draft_focus_far_recovered":int((addition & far).sum()),
                             "view_added_total":int(addition.sum())}
            phase = {"fine":"proposition initiale", "verified":"contrôle par contraste",
                     "continuity":"contrôle par continuité", "rgb":"couloir RGB",
                     "gray":"couloir en niveaux de gris", "hybrid":"couloir RGB et gris",
                     "regional_veto":"rejet des ajouts proches du fond",
                     "regional_support":"ajouts appuyés par le contexte",
                     "rescue_confidence":"extension locale avec confiance intermédiaire",
                     "rescue_appearance":"extension locale par apparence",
                     "outline":"contour relié et recalé", "outline_veto":"contour relié avec rejet du fond"}
            if arm in phase:
                save(name+"-"+arm,("Omissions simulées" if name == "pilot" else "Gestes réels")
                     + " · " + phase[arm],mask[view])
        records["models"][name] = evidence
    (assets/"index.html").write_text(
        '<!doctype html><meta charset="utf-8"><title>6V1A9539 · Contrôle des ajouts</title>'
        '<style>body{font:16px system-ui;background:#222830;color:#eee;margin:24px}'
        'main{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:18px}'
        'figure{margin:0}img{width:100%}</style><h1>6V1A9539</h1>'
        '<p>La couleur indique la sélection. Le rendu de diagnostic est éclairci et utilise '
        'le LCP avec correction d’aberration chromatique désactivée. La référence du bras '
        'reste un brouillon, utilisé uniquement pour localiser le défaut.</p><main>'
        + "".join(panels) + "</main>",encoding="utf-8")
    return records


def report_case(models, rgb, guide, labels, probe, threshold, device, budget, plan):
    far = (labels == 255) & ~dilate(guide,24) & dilate(guide,REACH)
    results = {}
    for name, model in models.items():
        budget()
        _, masks = replay(model,rgb,guide,probe,threshold,device,budget,
                          plan.get("continuity_gap"),plan.get("corridor"),plan.get("regional",False),
                          plan.get("rescue",False),plan.get("outline"))
        results[name] = {key:score(mask,guide,labels,far) for key,mask in masks.items()}
    return results


def summarize(records, models):
    result = {}
    for name in models:
        result[name] = {}
        for method in records[0]["scores"][name]:
            rows = [r["scores"][name][method] for r in records]
            m = {k:sum(r[k] for r in rows) for k in rows[0]}
            ratios = [r["far_recovered"]/r["far_missing"] for r in rows if r["far_missing"]]
            m["median_far_recovery"] = median(ratios) if ratios else None
            m["addition_precision"] = m["true_added"]/max(1,m["true_added"]+m["false_added"])
            result[name][method] = m
    return result


def run(path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(path)
    for filename, digest in plan["hashes"].items():
        if sha256(filename) != digest:
            raise ValueError(f"Frozen input changed: {filename}")
    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.use_deterministic_algorithms(True)
    start, process = monotonic(), psutil.Process()

    def budget():
        if psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4*1024**3:
            raise MemoryError("Segment replay exceeded its RAM budget")
        if torch.cuda.memory_allocated() > 4*1024**3 or monotonic()-start > plan["max_seconds"]:
            raise RuntimeError("Segment replay exceeded its VRAM or time budget")

    models = {}
    for name, file in plan["models"].items():
        weights = torch.load(file,map_location="cpu",weights_only=True)
        model = GuidedCutout()
        model.load_state_dict(weights["model"])
        models[name] = model.to(device).eval()
    probe = Path(plan["probe"]).resolve()
    threshold = plan["threshold"]
    Path(plan["assets"]).mkdir(parents=True,exist_ok=False)
    diag = diagnostic(plan,models,probe,threshold,device,budget)
    print("Diagnostic ready",flush=True)
    cases = load_cases(read_json(Path(plan["confirmation"])))
    by_target = {}
    for row in cases:
        by_target.setdefault(row["object_id"],[]).append(row)
    real, controlled = [], []
    rng = random.Random(plan["validation_seed"])
    for group in by_target.values():
        budget()
        rgb, labels = read_object(group)
        for row in group:
            guide = raster(row)
            crop = case_crop(guide,REACH+128)
            real.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                         "gesture_sha256":row["gesture_mask_sha256"],"truth_sha256":row["truth_sha256"],
                         "scores":report_case(models,rgb[crop],guide[crop],labels[crop],probe,threshold,device,budget,plan)})
            del guide
        trace = next(row for row in group if row["guide"] == "trace")
        for color,target,guide,origin,radius in examples(rgb,labels,rng,len(plan["test_radii"]),plan["test_radii"]):
            controlled.append({"image":Path(trace["image"]).name,"object_id":trace["object_id"],"origin":origin,
                               "radius":radius,"truth_sha256":trace["truth_sha256"],
                               "scores":report_case(models,color,guide,target,probe,threshold,device,budget,plan)})
        print(f"Validation {Path(trace['image']).name}: {len(real)} real, {len(controlled)} controlled",flush=True)
    if len(real) != 16 or len(controlled) != 24:
        raise ValueError("Frozen comparison incomplete")
    real_summary, controlled_summary = summarize(real,models), summarize(controlled,models)
    criteria = plan["criteria"]
    decisions = {}
    methods = ("rgb","gray","hybrid") if "corridor" in plan else (
        "continuity" if plan.get("continuity_gap") is not None else "verified",)
    if plan.get("regional"):
        methods = ("regional_veto","regional_support")
    if plan.get("rescue"):
        methods = ("rescue_confidence","rescue_appearance")
    if "outline" in plan:
        methods = ("outline","outline_veto")
    for name in models:
        r, c = real_summary[name], controlled_summary[name]
        decisions[name] = {method:bool(
            r[method]["false_added"] <= criteria["max_false_addition_ratio"]*r["fine"]["false_added"]
            and r[method]["far_recovered"] >= criteria["min_far_retention"]*r["fine"]["far_recovered"]
            and c[method]["far_recovered"] >= criteria["min_far_retention"]*c["fine"]["far_recovered"]
            and not r[method]["removed_original"] and not c[method]["removed_original"])
                           for method in methods}
        if plan.get("rescue") or "outline" in plan:
            limits = plan["rescue_criteria"]
            for method in methods:
                added_true = r[method]["true_added"]-r["regional_veto"]["true_added"]
                added_false = r[method]["false_added"]-r["regional_veto"]["false_added"]
                clean_enough = added_true/max(1,added_true+added_false)>=limits["min_addition_precision"]
                simulated = (c[method]["false_added"]-c["regional_veto"]["false_added"]
                             <= limits["max_controlled_extra_false"])
                decisions[name][method] &= clean_enough and simulated and added_true>=limits["min_added_true"]
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(path),"real":real,"controlled":controlled,
                       "real_summary":real_summary,"controlled_summary":controlled_summary,
                       "numerical_gate":decisions,"evaluated_gates":methods,"diagnostic_9539":diag,"training_run":False,
                       "seconds":monotonic()-start,"peak_ram_bytes":getattr(process.memory_info(),"peak_wset",None),
                       "peak_cuda_bytes":torch.cuda.max_memory_allocated()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
