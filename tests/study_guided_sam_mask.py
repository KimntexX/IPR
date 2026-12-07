"""Evaluate full-object SAM mask prompts on recorded IPR gestures at native size."""

import argparse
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
from guided_cutout_completion import native_refine
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object


def quality(mask, reference):
    foreground, background = reference==255, reference==0
    return {"false_added":int((mask&background).sum()),
            "missing":int((~mask&foreground).sum())}


def improvement(guide_cost, result):
    start = guide_cost["false_added"]+guide_cost["missing"]
    end = result["false_added"]+result["missing"]
    return (start-end)/start if start else None


def anchors(mask):
    foreground = ~dilate(~mask,3)
    background = dilate(mask,22) & ~dilate(mask,6)
    points, labels = [], []
    for label, eligible in ((1,foreground),(0,background)):
        yx = np.argwhere(eligible)
        if not yx.size:
            continue
        yx = yx[::max(1,len(yx)//4096)]
        distance = ((yx-yx.mean(axis=0))**2).sum(axis=1)
        next_point = int(distance.argmin())
        distance[:] = np.inf
        for _ in range(min(6,len(yx))):
            coord = yx[next_point]
            points.append(coord[::-1]*4+1.5)
            labels.append(label)
            distance = np.minimum(distance,((yx-coord)**2).sum(axis=1))
            next_point = int(distance.argmax())
    return np.asarray(points,np.float32),np.asarray(labels,np.int32)


def bounding_crop(guide):
    left,top,right,bottom = Image.fromarray(guide).getbbox()
    margin = max(128,round(.18*max(right-left,bottom-top)))
    h,w = guide.shape
    return np.s_[max(0,top-margin):min(h,bottom+margin),max(0,left-margin):min(w,right+margin)]


def prompts(rgb, guide):
    h,w = guide.shape
    scale = 1024/max(h,w)
    small = (max(1,round(w*scale)),max(1,round(h*scale)))
    image = np.asarray(Image.fromarray(rgb).resize(small,Image.Resampling.BOX))
    view = Image.fromarray(guide.astype(np.uint8)*255).resize(small,Image.Resampling.BOX)
    lr = (1024-small[0])//2
    tb = (1024-small[1])//2
    padded = np.pad(image,((tb,1024-small[1]-tb),(lr,1024-small[0]-lr),(0,0)),mode="edge")
    stage = Image.new("L",(1024,1024))
    stage.paste(view,(lr,tb))
    coverage = np.asarray(stage.resize((256,256),Image.Resampling.BOX),dtype=np.float32)/255
    return padded,(8*coverage-4)[None],(lr,tb,lr+small[0],tb+small[1])


def predictions(predictor, rgb, guide, probe):
    image, coarse_prompt, box = prompts(rgb,guide)
    coordinates,labels = anchors(coarse_prompt[0]>0)
    original = Image.fromarray(guide)
    proxy = original.resize((512,512),Image.Resampling.NEAREST)
    core = ~dilate(~np.asarray(proxy),3)
    native_core = np.asarray(Image.fromarray(core).resize(guide.shape[::-1],Image.Resampling.NEAREST)) & guide
    predictor.set_image(image)
    result = {}
    for name in ("mask","mask_points"):
        clicks = {"point_coords":coordinates,"point_labels":labels} if name=="mask_points" and labels.size else {}
        logits,quality_estimate,_ = predictor.predict(mask_input=coarse_prompt,multimask_output=False,
                                                       return_logits=True,**clicks)
        if not np.isfinite(logits).all() or not np.isfinite(quality_estimate).all():
            raise ValueError("Nonfinite SAM scores")
        resized = Image.fromarray(logits[0]).crop(box).resize(guide.shape[::-1],Image.Resampling.BILINEAR)
        result[name] = np.asarray(resized)>0
    # Preserve the broad interior of the gesture and keep the native boundary pass.
    result["guard_native"] = native_refine(probe,rgb,result["mask_points"]|native_core) | native_core
    predictor.reset_predictor()
    return result


def panel(out, key, rgb, masks):
    photo = Image.fromarray(rgb)
    photo.thumbnail((720,720))
    gray = photo.convert("L").convert("RGB")
    cards = []
    for name,mask in masks.items():
        area = Image.fromarray(mask).resize(photo.size,Image.Resampling.NEAREST).convert("L")
        image = Image.composite(photo,gray,area)
        filename = f"{key}-{name}.jpg"
        image.save(out/filename,quality=94)
        cards.append(f'<figure><figcaption>{html.escape(name)}</figcaption><img loading="lazy" src="{filename}"></figure>')
    return "".join(cards)


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for file,digest in plan["hashes"].items():
        if sha256(file)!=digest:
            raise ValueError(f"Frozen input changed: {file}")
    out = Path(plan["assets"])
    out.mkdir(parents=True,exist_ok=False)
    probe = Path(plan["probe"]).resolve()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",plan["weights"],device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
    started, process = monotonic(),psutil.Process()
    records, gallery = [], []
    cases = load_cases(read_json(Path(plan["confirmation"])))
    previous_photo = None
    with torch.inference_mode():
        for row in cases:
            if (monotonic()-started>plan["max_seconds"] or psutil.virtual_memory().percent>=92
                    or process.memory_info().rss>4*1024**3 or torch.cuda.memory_allocated()>5*1024**3):
                raise RuntimeError("SAM mask study exceeded its budget")
            if previous_photo!=row["object_id"]:
                rgb,truth = read_object([row])
                previous_photo = row["object_id"]
            guide = raster(row)
            box = bounding_crop(guide)
            key = f"{row['object_id']}-{row['guide']}"
            photo = Path(row["image"]).name
            baseline = quality(guide,truth)
            proposed = predictions(predictor,rgb[box],guide[box],probe)
            variants = {}
            for name, local in proposed.items():
                full = guide.copy()
                full[box] = local
                q = quality(full,truth)
                variants[name] = {**q,"reduction":improvement(baseline,q)}
            records.append({"image":photo,"object_id":row["object_id"],"guide":row["guide"],
                            "category":row["category"],"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"],"baseline":baseline,"variants":variants})
            gallery.append(f'<h2>{html.escape(photo)} &middot; {row["guide"]}</h2><section>'
                           +panel(out,key,rgb[box],{"Trac&eacute;":guide[box],"Masque SAM":proposed["mask"],
                                "SAM guid&eacute;":proposed["mask_points"],"Garde et contour":proposed["guard_native"],
                                "R&eacute;f&eacute;rence":truth[box]==255})+"</section>")
            print(f"{len(records)}/{len(cases)} {photo} {row['guide']}",flush=True)

        shape = (6959,4639)
        case = plan["diagnostic"]
        raw = np.memmap(case["rgb"],mode="r",dtype=np.uint8,shape=(*shape,3))
        full = np.memmap(case["guide"],mode="r",dtype=np.bool_,shape=shape)
        box = bounding_crop(full)
        diagnostic = predictions(predictor,raw[box],full[box],probe)
        gallery.append('<h2>6V1A9539 &middot; diagnostic visuel</h2><section>'
                       +panel(out,"9539",raw[box],{"Trace":full[box],**diagnostic})+"</section>")
    (out/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>SAM et tracé IPR</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>Correction du masque sur des gestes relus</h1>'
        +''.join(gallery)+'</html>',encoding="utf-8")
    summary = {}
    for name in records[0]["variants"]:
        stats = [r["variants"][name] for r in records]
        summary[name] = {"median_error_reduction":median(s["reduction"] for s in stats if s["reduction"] is not None),
                         "gestures_85":sum(s["reduction"] is not None and s["reduction"]>=.85 for s in stats),
                         "regressions":sum(s["reduction"] is not None and s["reduction"]<0 for s in stats),
                         "false_added":sum(s["false_added"] for s in stats),"missing":sum(s["missing"] for s in stats)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "percent_target":85,"training_run":False,"blind_set_opened":False,
                       "seconds":monotonic()-started})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output)
