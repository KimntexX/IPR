"""Short native-resolution pilot with locked train/validation manifests."""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
import hashlib
import html
import json
from pathlib import Path
import random
import statistics
import time

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import read_rgb, sha256, write_json
from guided_cutout_cnn import GuidedCutout, boundary_loss, masked_loss
from prepare_guided_cutout import overlay, read_json
from segmentation_annotation import rasterize
from study_guided_cutout_classical import measure


def dilate(mask, radius):
    if not radius:
        return mask
    # A union of translated intervals doubles the reachable distance each pass.
    result = mask.copy()
    for axis in (1, 0):
        reached = 0
        limit = min(radius, mask.shape[axis]-1)
        while reached < limit:
            shift = min(limit-reached, reached+1)
            previous = result.copy()
            if axis == 1:
                result[:, shift:] |= previous[:, :-shift]
                result[:, :-shift] |= previous[:, shift:]
            else:
                result[shift:, :] |= previous[:-shift, :]
                result[:-shift, :] |= previous[shift:, :]
            reached += shift
    return result


def feature_planes(rgb, guide, band_radius=32):
    """Quantized signed distance to the guide boundary, clipped at 32 px."""
    distance = np.full(guide.shape, 32, dtype=np.int8)
    band = None
    for radius in (32, 16, 8, 4, 2, 1):
        near = dilate(guide, radius) & dilate(~guide, radius)
        distance[near] = radius
        if radius == 32:
            band = near
    distance[~guide] *= -1
    if band_radius != 32:
        band = dilate(guide, band_radius) & dilate(~guide, band_radius)
    return (rgb, guide, distance, band)


def tensor(data, device):
    rgb, guide, distance = data[:3]
    features = np.concatenate((rgb.transpose(2,0,1).astype(np.float32)/255,
                               guide[None], distance[None].astype(np.float32)/32), axis=0)
    return torch.from_numpy(features).to(device)


def read_object(rows):
    row = rows[0]
    if sha256(row["image"]) != row["source_sha256"] or sha256(row["truth"]) != row["truth_sha256"]:
        raise ValueError("Source or reference fingerprint changed")
    rgb, meta = read_rgb(row["image"], max(row["native_size"]))
    with Image.open(row["truth"]) as image:
        labels = np.array(image)
    if list(labels.shape[::-1]) != row["native_size"] or meta["analysis_size"] != row["native_size"]:
        raise ValueError("Native reference geometry changed")
    return rgb, labels


def raster(row):
    mask, _, _ = rasterize(tuple(row["native_size"]), row["entries"])
    if row.get("guide_raster_sha256") and hashlib.sha256(mask.tobytes()).hexdigest() != row["guide_raster_sha256"]:
        raise ValueError("Frozen guide raster changed")
    return np.asarray(mask) == 255


def make_overview(rgb, guide):
    bounds = Image.fromarray(guide).getbbox()
    if bounds is None:
        raise ValueError("Overview needs a nonempty guide")
    left, top, right, bottom = bounds
    margin = max(96, round(.2*max(right-left, bottom-top)))
    height,width = guide.shape
    box = max(0,left-margin), max(0,top-margin), min(width,right+margin), min(height,bottom+margin)
    left,top,right,bottom = box
    color = Image.fromarray(rgb[top:bottom,left:right]).resize((96,96),Image.Resampling.BOX)
    coverage = Image.fromarray(guide[top:bottom,left:right].astype(np.uint8)*255)
    coverage = coverage.resize((96,96),Image.Resampling.BOX)
    return np.dstack((np.asarray(color),np.asarray(coverage))), box


def overview_indices(box, x, y, side):
    left,top,right,bottom = box
    centers = np.arange(side//8)*8+4
    columns = np.clip((x+centers-left)*24//(right-left),0,23)
    rows = np.clip((y+centers-top)*24//(bottom-top),0,23)
    return rows[:,None]*24+columns[None,:]


def native_patches(rgb, labels, guide, rng, count=4, side=192, use_context=False, band_radius=32, *, error_centers=None):
    # Sample both misplaced and already adequate contour areas. Selection uses TRAIN truth only.
    sparse = guide[::8, ::8]
    boundary = dilate(sparse, 1) & dilate(~sparse, 1)
    sampled = labels[::8, ::8]
    error = boundary & (sampled != 128) & (sparse != (sampled == 255))
    picks = [np.argwhere(boundary), np.argwhere(error)]
    directed = error_centers(error, sparse) if error_centers is not None else None
    h,w = guide.shape
    if min(h,w) < side or not picks[0].size:
        raise ValueError("Reference needs a nonempty native guide boundary and a complete tile")
    patches = []
    overview = make_overview(rgb,guide) if use_context else None
    for index in range(count):
        choices = picks[1] if index % 2 and picks[1].size else picks[0]
        if directed is not None and index%2:
            requested=directed[(index//2)%len(directed)]
            if requested.size:
                choices=requested
        cy,cx = choices[rng.randrange(len(choices))]*8
        x = int(np.clip(int(cx)+rng.randrange(-32,33)-side//2,0,w-side))
        y = int(np.clip(int(cy)+rng.randrange(-32,33)-side//2,0,h-side))
        patch = np.s_[y:y+side,x:x+side]
        margin = max(32, band_radius)
        x0,y0,x1,y1 = max(0,x-margin),max(0,y-margin),min(w,x+side+margin),min(h,y+side+margin)
        context = np.s_[y0:y1,x0:x1]
        center = np.s_[y-y0:y-y0+side,x-x0:x-x0+side]
        _,_,distance,band = feature_planes(rgb[context], guide[context], band_radius)
        sample = (rgb[patch].copy(),guide[patch].copy(),distance[center].copy(),
                  band[center].copy(),labels[patch].copy())
        if overview is not None:
            image, box = overview
            sample += (image, overview_indices(box,x,y,side))
        patches.append(sample)
    return patches


def predict(model, rgb, guide, device, budget, core=384, halo=96, band_radius=32):
    result = guide.copy()
    h,w = guide.shape
    tile_batch = []
    overview, box = None, None
    if model.use_context and guide.any():
        image, box = make_overview(rgb,guide)
        with torch.inference_mode():
            overview = model.encode_context(torch.from_numpy(image).to(device).permute(2,0,1)[None].float()/255)

    def flush():
        if not tile_batch:
            return
        budget()
        with torch.inference_mode():
            features = torch.stack([tensor(row[0],device) for row in tile_batch])
            if overview is None:
                logits = model(features)
            else:
                indices = torch.from_numpy(np.stack([row[4] for row in tile_batch])).to(device)
                logits = model(features, overview.expand(len(tile_batch),-1,-1,-1), indices)
            masks = (logits[:,0]>=0).cpu().numpy()
        for (_, band, center, destination, _), mask in zip(tile_batch,masks):
            output = result[destination]
            output[band] = mask[center][band]
        tile_batch.clear()

    for y in range(0,h,core):
        for x in range(0,w,core):
            y1,x1 = min(h,y+core),min(w,x+core)
            patch = np.s_[max(0,y-halo):min(h,y+core+halo), max(0,x-halo):min(w,x+core+halo)]
            part = guide[patch]
            if part.min() == part.max():
                continue
            top,left = max(0,halo-y),max(0,halo-x)
            bottom,right = max(0,y+core+halo-h),max(0,x+core+halo-w)
            padded = np.pad(part,((top,bottom),(left,right)),mode="edge")
            color = np.pad(rgb[patch],((top,bottom),(left,right),(0,0)),mode="edge")
            features = feature_planes(color,padded,band_radius)
            center = np.s_[halo:halo+y1-y,halo:halo+x1-x]
            active = features[3][center]
            if active.any():
                indices = overview_indices(box,x-halo,y-halo,core+2*halo) if box is not None else None
                tile_batch.append((features,active,center,np.s_[y:y1,x:x1],indices))
            if len(tile_batch) == 2:
                flush()
    flush()
    return result


def run(plan_path):
    plan = read_json(plan_path)
    if plan["steps"] < 128 or plan["steps"] % 128 or plan["batch"] < 1:
        raise ValueError("Expected complete 128-step checkpoint intervals")
    preservation = tuple(plan.get("preservation_weights", (1, 1)))
    use_context = plan.get("overview_context", False)
    band_radius = plan.get("band_radius", 32)
    edge_weight = plan.get("boundary_weight", 0)
    initial = plan.get("initial_checkpoint")
    if type(band_radius) is not int or not 1 <= band_radius <= 96 or not 0 <= edge_weight <= 1:
        raise ValueError("Invalid edge loss weight or native correction radius")
    if initial is not None and initial not in plan["hashes"]:
        raise ValueError("Initial checkpoint fingerprint is missing")
    if type(use_context) is not bool:
        raise ValueError("Expected a Boolean overview option")
    if len(preservation) != 2 or any(type(weight) is not int or weight < 1 for weight in preservation):
        raise ValueError("Expected positive integer weights for retaining foreground and background")
    for path, digest in plan["hashes"].items():
        if sha256(path)!=digest:
            raise ValueError(f"Frozen input changed: {path}")
    started = time.perf_counter()
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    torch.set_num_threads(2)
    torch.manual_seed(plan["seed"])
    rng = random.Random(plan["seed"])
    device = torch.device("cuda")
    if not torch.cuda.is_available():
        raise RuntimeError("CUDA unavailable")
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    torch.use_deterministic_algorithms(True)
    process = psutil.Process()

    def budget():
        if (psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3
                or torch.cuda.memory_allocated()>4*1024**3):
            raise MemoryError("Pilot memory budget reached")
        if time.perf_counter()-started>plan["max_seconds"]:
            raise TimeoutError("Pilot time limit reached")

    classical = read_json(Path(plan["classical"]))
    base = [r for r in read_json(Path(plan["guides"]))["records"] if r["guide"]=="trace"]
    excluded = set(plan.get("excluded_source_stems", []))
    held_groups = set(plan.get("excluded_leakage_groups", []))
    excluded_objects = {r["object_id"] for r in base if r["leakage_group"] in held_groups}
    base = [r for r in base if r["object_id"] not in excluded_objects]
    if any(Path(row["image"]).stem.upper() in excluded for row in base):
        raise ValueError("Reserved photo occurs in the development corpus")
    if any(row["split"] not in {"train","validation"} for row in base):
        raise ValueError("Train/validation only")
    for key in ("capture_id","leakage_group","source_sha256"):
        if {r[key] for r in base if r["split"]=="train"} & {r[key] for r in base if r["split"]=="validation"}:
            raise ValueError("Partition overlap")
    by_id = {r["object_id"]:r for r in base}
    pairs = {r["object_id"]:[r] for r in base}
    for row in classical["broad_paint_guides"]+read_json(Path(plan["manual"]))["records"]:
        if row["object_id"] in excluded_objects:
            continue
        original = by_id[row["object_id"]]
        if any(row[key]!=original[key] for key in ("split","native_size","revision")):
            raise ValueError("Guide/reference identity differs")
        pairs[row["object_id"]].append(row)
    patches = defaultdict(list)
    for object_id,rows in pairs.items():
        if rows[0]["split"]!="train":
            continue
        budget()
        rgb,labels = read_object(rows)
        for row in rows:
            patches[rows[0]["capture_id"]].extend(
                native_patches(rgb,labels,raster(row),rng,use_context=use_context,band_radius=band_radius))
    del rgb,labels
    model = GuidedCutout(use_context=use_context).to(device)
    if initial is not None:
        state = torch.load(initial, map_location="cpu", weights_only=True)
        model.load_state_dict(state["model"])
    if edge_weight:
        model.boundary_head = torch.nn.Conv2d(16, 1, 1).to(device)
    parameter_count = sum(p.numel() for p in model.parameters())
    optimizer = torch.optim.AdamW(model.parameters(),lr=plan["learning_rate"])
    losses = []
    captures = sorted(patches)
    print("parameters",parameter_count,"patches",sum(map(len,patches.values())),"captures",len(captures),flush=True)
    for step in range(plan["steps"]):
        budget()
        batch = [rng.choice(patches[c]) for c in rng.sample(captures,plan["batch"])]
        features = torch.stack([tensor(p,device) for p in batch])
        band,labels = [torch.from_numpy(np.stack([p[index] for p in batch])).to(device)[:,None] for index in (3,4)]
        optimizer.zero_grad(set_to_none=True)
        if use_context:
            overview = torch.from_numpy(np.stack([p[5] for p in batch])).to(device).permute(0,3,1,2).float()/255
            indices = torch.from_numpy(np.stack([p[6] for p in batch])).to(device)
            outputs = model(features,model.encode_context(overview),indices,return_boundary=bool(edge_weight))
        else:
            outputs = model(features,return_boundary=bool(edge_weight))
        logits = outputs[0] if edge_weight else outputs
        loss = masked_loss(logits,labels,features[:,3:4],band,preservation)
        if edge_weight:
            loss = loss + edge_weight * boundary_loss(outputs[1], labels, band)
        if not torch.isfinite(loss):
            raise ValueError("Non-finite loss")
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(),1,error_if_nonfinite=True)
        optimizer.step()
        losses.append(float(loss.detach()))
        if (step+1)%128==0:
            print("step",step+1,"loss",statistics.mean(losses[-128:]),flush=True)
        if (step+1)%128==0 and (not plan.get("final_checkpoint_only") or step+1 == plan["steps"]):
            checkpoint = assets/f"step-{step+1}.pt"
            with checkpoint.open("xb") as stream:
                torch.save({"model":model.state_dict(),"optimizer":optimizer.state_dict(),"step":step+1,
                            "overview_context":use_context,"boundary_weight":edge_weight,
                            "band_radius":band_radius},stream)
    model.eval()
    del patches,optimizer,features,labels,band,batch
    classical_by_case = {(r["object_id"],r["guide"]):r for r in classical["validation"]}
    records,cards = [],[]
    for object_id,rows in pairs.items():
        if rows[0]["split"]!="validation":
            continue
        budget()
        rgb,labels = read_object(rows)
        known,truth = labels!=128,labels==255
        proxy = Image.fromarray(rgb)
        proxy.thumbnail((640,640))
        figures = []
        for row in rows:
            guide = raster(row)
            tag = "manual_"+row["guide"] if row["origin"].startswith("assistant") else row["guide"]
            witness = classical_by_case[object_id,tag]
            tick = time.perf_counter()
            pred = predict(model,rgb,guide,device,budget,band_radius=band_radius)
            elapsed = time.perf_counter()-tick
            raw = measure(guide,truth,known)
            if raw != witness["raw"]:
                raise ValueError("Comparator guide differs")
            records.append({"object_id":object_id,"guide":tag,"category":row["category"],
                            "extra_background_pixels":int(np.count_nonzero(pred & ~truth & known)),
                            "missed_foreground_pixels":int(np.count_nonzero(~pred & truth & known)),
                            "raw":raw,"classical":witness["refined"],"cnn":measure(pred,truth,known),
                            "seconds":elapsed,"masked_pixels_changed":int(np.count_nonzero(pred!=guide))})
            for title,mask in (("Guide",guide),("CNN",pred),("Reference",truth)):
                name = f"{object_id}-{tag}-{title}.jpg"
                small = np.asarray(Image.fromarray(mask).resize(proxy.size,Image.Resampling.NEAREST))
                overlay(np.asarray(proxy),small).save(assets/name,quality=90)
                figures.append(f'<figure><figcaption>{tag} / {title}</figcaption><img loading="lazy" src="{name}"></figure>')
        title = html.escape(Path(rows[0]["image"]).name+" / "+rows[0]["category"])
        cards.append(f'<article><h2>{title}</h2><section>{"".join(figures)}</section></article>')
        print("validation",Path(rows[0]["image"]).name,rows[0]["category"],flush=True)
    summary = {}
    for kind in sorted({r["guide"] for r in records}):
        rows = [r for r in records if r["guide"]==kind]
        summary[kind] = {"objects":len(rows),"iou_regressions":sum(r["cnn"]["iou"]<r["raw"]["iou"] for r in rows),
            **{metric:{mode:statistics.median(r[mode][metric] for r in rows) for mode in ("raw","classical","cnn")}
               for metric in ("iou","boundary_f_2px","boundary_f_5px")}}
    (assets/"index.html").write_text('<!doctype html><meta charset="utf-8"><title>Pilote CNN IPR</title>'
        '<style>body{background:#222830;color:white;font:16px system-ui;margin:24px}'
        'section{display:grid;grid-template-columns:repeat(3,1fr);gap:12px}figure{margin:0}img{width:100%}</style>'
        '<h1>Guide, CNN et référence</h1>'+''.join(cards),encoding="utf-8")
    write_json(Path(plan["result"]),{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
        "plan_sha256":sha256(plan_path),"parameters":parameter_count,"steps":plan["steps"],
        "preservation_weights":{"foreground":preservation[0],"background":preservation[1]},"overview_context":use_context,
        "losses":losses,"validation":records,"summary":summary,
        "boundary_weight":edge_weight,"band_radius":band_radius,
        "train_captures":len(captures),
        "train_objects":sum(rows[0]["split"] == "train" for rows in pairs.values()),
        "checkpoint_sha256":sha256(checkpoint),"model_seconds":time.perf_counter()-started,
        "peak_ram_bytes":getattr(process.memory_info(),"peak_wset",None),
        "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"test_opened":False})
    print(json.dumps(summary),flush=True)


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    run(parser.parse_args().plan)
