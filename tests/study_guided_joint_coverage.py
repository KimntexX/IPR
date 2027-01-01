"""Measure where distinct segmentation proposals cover errors and cache their binary masks."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil
import torch
from PIL import Image

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cascadepsp import refine, upstream
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_sam_coverage import mask_candidates
from study_guided_sam_details import reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality


def ceiling(guide, proposals, truth, thin):
    """Use the reference solely to audit fixed proposals, never for model output."""
    reachable_fg = guide.copy()
    reachable_bg = ~guide
    for mask in proposals:
        reachable_fg |= mask
        reachable_bg |= ~mask
    fg, bg = truth == 255, truth == 0
    missing = fg & ~reachable_fg
    spill = bg & ~reachable_bg
    far = fg & ~dilate(guide, 24)
    return {
        "missing": int(missing.sum()), "false_added": int(spill.sum()),
        "thin_reachable": int((thin & reachable_fg).sum()), "thin_total": int(thin.sum()),
        "far_reachable": int((far & reachable_fg).sum()), "far_total": int(far.sum()),
    }


def assess(truth, guide, sam, cascade):
    features = reference_features(truth, guide)
    before = quality(guide, truth)
    estimates = {
        "sam_ceiling": ceiling(guide, sam.values(), truth, features["thin"]),
        "joint_ceiling": ceiling(guide, (*sam.values(), *cascade.values()), truth, features["thin"]),
    }
    for values in estimates.values():
        values["reduction"] = improvement(before, values)
    return before, estimates


def make_models(plan, budget):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    device = torch.device("cuda")
    net = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["sam_weights"], device=device,
                     apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(net, max_hole_area=0, max_sprinkle_area=0)
    base = {k:v.detach().cpu().clone() for k,v in net.sam_mask_decoder.state_dict().items()}
    tuned = torch.load(plan["decoder"], map_location="cpu", weights_only=True)
    Module, global_pass, native_pass = upstream(Path(plan["package"]))
    released = torch.load(plan["weights"], map_location="cpu", weights_only=True)
    cascade = Module()
    cascade.load_state_dict({k.removeprefix("module."):v for k,v in released.items()}, strict=True)
    del released
    cascade.eval().to(device)
    cascade.register_forward_pre_hook(lambda _net,_args: budget())

    def predict(rgb, guide):
        sam = mask_candidates(rgb, guide, predictor, budget, plan, base, tuned)
        csp = dict(refine(rgb, guide, cascade, global_pass, native_pass, device, plan["side"]))
        return sam, csp

    return predict


def run(plan_path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for file, digest in plan["hashes"].items():
        if sha256(file) != digest:
            raise ValueError(f"Frozen input changed: {file}")
    start, process = monotonic(), psutil.Process()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.cuda.reset_peak_memory_stats()

    def budget():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Joint audit exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.max_memory_allocated() > 5*1024**3:
            raise MemoryError("Joint audit exceeded process budget")

    predict = make_models(plan, budget)
    frozen_sam = read_json(Path(plan["sam_ceiling_result"]))["records"]
    frozen_cascade = read_json(Path(plan["cascade_result"]))["records"]
    key = lambda r: (r["object_id"],r["guide"])
    sam_witness = {key(r):r["variants"]["pixel_oracle"] for r in frozen_sam}
    csp_witness = {key(r):r["variants"] for r in frozen_cascade}
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    rows = load_cases(read_json(Path(plan["confirmation"])))
    last, records = None, []
    with torch.inference_mode():
        for row in rows:
            budget()
            if last != row["object_id"]:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            area = bounding_crop(guide)
            sam, cascade = predict(rgb[area], guide[area])
            sides = (area[0].start,area[0].stop,area[1].start,area[1].stop)
            local_before, estimates = assess(truth[area],guide[area],sam,cascade)
            before = quality(guide,truth)
            outside = {kind:before[kind]-local_before[kind] for kind in before}
            for item in estimates.values():
                for kind,value in outside.items():
                    item[kind] += value
                item["reduction"] = improvement(before,item)
            witness = sam_witness[key(row)]
            if any(estimates["sam_ceiling"][k] != witness[k] for k in ("missing","false_added")):
                raise ValueError("Frozen SAM coverage changed")
            for name,mask in cascade.items():
                local_counts = quality(mask,truth[area])
                if any(local_counts[k]+outside[k] != csp_witness[key(row)][name][k] for k in outside):
                    raise ValueError(f"Frozen CascadePSP output changed: {name}")
            target = assets/f"{row['object_id']}-{row['guide']}.npz"
            np.savez_compressed(target, area=sides, shape=guide[area].shape,
                                **{f"sam_{k}":np.packbits(m) for k,m in sam.items()},
                                **{f"cascade_{k}":np.packbits(m) for k,m in cascade.items()})
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "category":row["category"],"baseline":before,"estimates":estimates,
                            "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                            "mask_cache":str(target),"mask_cache_sha256":sha256(target)})
            print(f"{len(records)}/{len(rows)}", flush=True)
        del rgb, truth, guide, sam, cascade
        raw = plan["diagnostic"]
        shape = (6959,4639)
        rgb = np.memmap(raw["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide = np.memmap(raw["guide"],dtype=np.bool_,mode="r",shape=shape)
        c = bounding_crop(guide)
        sam,cascade = predict(rgb[c],guide[c])
        x,y,_,_ = raw["view"]
        lx,ly,rx,ry = plan["arm_focus_xyxy"]
        arms = np.s_[y+ly-c[0].start:y+ry-c[0].start,x+lx-c[1].start:x+rx-c[1].start]
        with Image.open(plan["draft"]) as image:
            reference = np.asarray(image)[ly:ry,lx:rx]
        _, arm = assess(reference,guide[c][arms],{k:v[arms] for k,v in sam.items()},
                        {k:v[arms] for k,v in cascade.items()})
    summary = {}
    for kind in records[0]["estimates"]:
        values = [r["estimates"][kind] for r in records]
        scores = [r["reduction"] for r in values if r["reduction"] is not None]
        thin = [r["thin_reachable"]/r["thin_total"] for r in values if r["thin_total"]]
        far = [r["far_reachable"]/r["far_total"] for r in values if r["far_total"]]
        summary[kind] = {"median_reduction":median(scores),"gestures_at_85":sum(x>=.85 for x in scores),
                         "median_thin_reachable":median(thin),"median_far_reachable":median(far)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"bounds":arm},"blind_set_opened":False,
                       "seconds":monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
