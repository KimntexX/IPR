"""Compare approximate guides with a native local RGB classifier, without fitting."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
import hashlib
import html
from pathlib import Path
import statistics
import time

import numpy as np
from PIL import Image, ImageFilter

from click_segmentation import boundary, read_rgb, sha256, write_json
from prepare_guided_cutout import overlay, read_json
from segmentation_annotation import rasterize


def broad_paint(truth, seed):
    """Simulate broad contiguous coverage with coarse horizontal brush passes."""
    height, width = truth.shape
    box = Image.fromarray(truth).getbbox()
    if box is None:
        raise ValueError("Empty target")
    left, top, right, bottom = box
    pitch = max(3, round(max(right-left, bottom-top)/23))
    scaled_size = (max(1, round((right-left)/pitch)), max(1, round((bottom-top)/pitch)))
    image = Image.fromarray(truth).crop(box).resize(scaled_size, Image.Resampling.BOX)
    coarse = np.asarray(image.filter(ImageFilter.GaussianBlur(.55))) >= 106
    rng = np.random.default_rng(seed)
    entries = []
    for y, line in enumerate(coarse):
        runs = np.flatnonzero(np.diff(np.pad(line.astype(np.int8), 1)))
        for start, end in zip(runs[::2], runs[1::2]):
            # Leave one small region untouched and vary the endpoints of each pass.
            if rng.random() < .065 and coarse.sum() > 16:
                continue
            px = np.array([left+(max(start, end-1)+.5)*((right-left)/scaled_size[0]),
                           left+(start+.5)*((right-left)/scaled_size[0])])
            px += rng.uniform(-.5, .5, 2)*pitch
            py = top+(y+.5)*(bottom-top)/scaled_size[1]+rng.uniform(-.23,.23)*pitch
            points = [[float(np.clip(x/width, 0, 1-1e-7)), float(np.clip(py/height, 0, 1-1e-7))] for x in px]
            entries.append({"kind":"brush", "points":points,"label":255,
                            "radius":max(.00005, min(.1, .62*pitch/max(width,height)))})
    if not entries:
        raise ValueError("Synthetic painting disappeared")
    return entries


def box_sum(values, radius):
    padded = np.pad(values, ((radius, radius), (radius, radius)), mode="edge")
    integral = np.pad(padded, ((1, 0), (1, 0))).cumsum(axis=0, dtype=np.float64)
    integral = integral.cumsum(axis=1)
    width = 2*radius+1
    return (integral[width:,width:]-integral[:-width,width:]
            -integral[width:,:-width]+integral[:-width,:-width]).astype(np.float32)


def refine(rgb, guide, radius=24, tile=512):
    """Local foreground/background means with a prior from the painted area."""
    result = guide.copy()
    height,width = guide.shape
    mask = guide.astype(np.float32)
    for y in range(0,height,tile):
        for x in range(0,width,tile):
            ox,oy = min(width,x+tile), min(height,y+tile)
            x0,y0,x1,y1 = max(0,x-radius),max(0,y-radius),min(width,ox+radius),min(height,oy+radius)
            patch = mask[y0:y1,x0:x1]
            if patch.min() == patch.max():
                continue
            center = np.s_[y-y0:oy-y0,x-x0:ox-x0]
            inside = box_sum(patch,radius)[center]
            samples = (2*radius+1)**2
            outside = samples-inside
            active = (inside >= .06*samples) & (outside >= .06*samples)
            if not active.any():
                continue
            delta = np.zeros(inside.shape,np.float32)
            for channel in rgb[y0:y1,x0:x1].transpose(2,0,1):
                total = box_sum(channel,radius)[center]
                fg = box_sum(channel*patch,radius)[center]
                bg = total-fg
                color = channel[center]
                delta += (color-bg/np.maximum(outside,1))**2-(color-fg/np.maximum(inside,1))**2
            delta += 350*(2*inside/samples-1)+100*(2*patch[center]-1)
            result[y:oy,x:ox][active] = delta[active] >= 0
    return result


def expand(mask, radius):
    """Square dilation using two separable passes."""
    result = mask.copy()
    for shift in range(1,radius+1):
        result[:,shift:] |= mask[:,:-shift]
        result[:,:-shift] |= mask[:,shift:]
    horizontal = result.copy()
    for shift in range(1,radius+1):
        result[shift:,:] |= horizontal[:-shift,:]
        result[:-shift,:] |= horizontal[shift:,:]
    return result


def measure(mask, truth, known):
    tp = int(np.count_nonzero(mask & truth))
    fp = int(np.count_nonzero(mask & known & ~truth))
    fn = int(np.count_nonzero(~mask & truth))
    edges, reference = boundary(mask), boundary(truth)
    result = {"iou":tp/(tp+fp+fn), "false_added":fp, "missing":fn}
    for radius in (2,5):
        safe = ~expand(~known,radius+1)
        a,b = edges & safe,reference & safe
        na,nb = np.count_nonzero(a),np.count_nonzero(b)
        p = np.count_nonzero(a & expand(b,radius))/na if na else 0
        r = np.count_nonzero(b & expand(a,radius))/nb if nb else 0
        result[f"boundary_f_{radius}px"] = float(2*p*r/(p+r)) if p+r else 0.0
    return result


def cases(manifest, manual):
    by_object = defaultdict(list)
    for row in read_json(manifest)["records"]:
        by_object[row["object_id"]].append(row)
    for row in read_json(manual)["records"]:
        by_object[row["object_id"]].append(row)
    return by_object


def run(args):
    groups = cases(args.manifest,args.manual)
    if args.output.exists():
        raise FileExistsError(args.output)
    args.assets.mkdir(parents=True,exist_ok=False)
    result_rows, guides, cards = [], [], []
    for object_id, rows in groups.items():
        row = rows[0]
        if row["split"] not in ("train","validation"):
            raise ValueError("Development objects only")
        if sha256(row["image"]) != row["source_sha256"] or sha256(row["truth"]) != row["truth_sha256"]:
            raise ValueError("Frozen input changed")
        with Image.open(row["truth"]) as image:
            labels = np.asarray(image)
        truth,known = labels==255,labels!=128
        entries = broad_paint(truth.astype(np.uint8)*255,row["seed"])
        image,_,_ = rasterize(tuple(row["native_size"]),entries)
        raster_hash = hashlib.sha256(image.tobytes()).hexdigest()
        guides.append({**{k:row[k] for k in ("object_id","split","category","revision","native_size","seed")},
                       "guide":"broad_paint","origin":"synthetic_from_reference","entries":entries,
                       "guide_raster_sha256":raster_hash})
        if row["split"] == "train":
            continue
        rgb,meta = read_rgb(row["image"],max(row["native_size"]))
        if list(rgb.shape[1::-1]) != row["native_size"]:
            raise ValueError("Expected native input")
        eval_rows = rows+[{"guide":"broad_paint","origin":"synthetic_from_reference","entries":entries,
                           "guide_raster_sha256":raster_hash}]
        proxy = Image.fromarray(rgb);proxy.thumbnail((640,640));small_rgb = np.asarray(proxy)
        panels = []
        for item in eval_rows:
            mask,_,_ = rasterize(tuple(row["native_size"]),item["entries"])
            if item.get("guide_raster_sha256") and hashlib.sha256(mask.tobytes()).hexdigest()!=item["guide_raster_sha256"]:
                raise ValueError("Guide raster changed")
            guide = np.asarray(mask)==255
            t0 = time.perf_counter()
            prediction = refine(rgb,guide)
            elapsed = time.perf_counter()-t0
            bucket = "manual_"+item["guide"] if item["origin"].startswith("assistant") else item["guide"]
            result_rows.append({"object_id":object_id,"image":row["image"],"category":row["category"],"guide":bucket,
                                "origin":item["origin"],"refine_seconds":elapsed,
                                "raw":measure(guide,truth,known),"refined":measure(prediction,truth,known),
                                "pixels_added":int(np.count_nonzero(prediction & ~guide)),
                                "pixels_removed":int(np.count_nonzero(~prediction & guide))})
            images = [("Guide",guide),("Affinage",prediction),("Reference",truth)]
            for title,binary in images:
                reduced = np.asarray(Image.fromarray(binary).resize(proxy.size,Image.Resampling.NEAREST))
                small_known = np.asarray(Image.fromarray(known).resize(proxy.size,Image.Resampling.NEAREST)) if title=="Reference" else None
                path = f"{object_id}-{bucket}-{title}.jpg"
                overlay(small_rgb,reduced,small_known).save(args.assets/path,quality=89)
                panels.append(f'<figure><figcaption>{bucket} / {title}</figcaption><img loading="lazy" src="{path}"></figure>')
        title = html.escape(Path(row["image"]).name+" / "+row["category"])
        cards.append(f'<article><h2>{title}</h2><section>{"".join(panels)}</section></article>')
        print(Path(row["image"]).name,row["category"],flush=True)
    summaries = {}
    for key in sorted({r["guide"] for r in result_rows}):
        subset = [r for r in result_rows if r["guide"]==key]
        summaries[key] = {"objects":len(subset), "counts_worse_iou":sum(r["refined"]["iou"]<r["raw"]["iou"] for r in subset),
                          **{name:{state:statistics.median(r[state][name] for r in subset) for state in ("raw","refined")}
                             for name in ("iou","boundary_f_2px","boundary_f_5px")}}
    (args.assets/"index.html").write_text('<!doctype html><meta charset="utf-8"><title>Affinage classique B5</title>'
        '<style>body{background:#222830;color:white;font:16px system-ui;margin:24px}section{display:grid;grid-template-columns:repeat(3,1fr);gap:12px}figure{margin:0}img{width:100%}</style>'
        '<h1>Guide, affinage classique et référence</h1>'+''.join(cards),encoding="utf-8")
    write_json(args.output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
        "input_sha256":{"guides":sha256(args.manifest),"manual":sha256(args.manual),"tool":sha256(__file__)},
        "policy":{"radius_native_px":24,"tile_px":512,"unknown_reference_label":128,
                  "broad_paint":"Reference-derived coarse passes, kept separate from hand-drawn input",
                  "hard_paint":"Initial partial paint kept as a stress case"},
        "broad_paint_guides":guides,"validation":result_rows,"summary":summaries,
        "training_started":False,"reserved_test_opened":False})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("manifest","manual","output","assets"):
        parser.add_argument(name,type=Path)
    run(parser.parse_args())
