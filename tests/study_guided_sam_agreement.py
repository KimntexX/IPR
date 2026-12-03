"""Measure conservative fusion of independent local prompt variants."""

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
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_edge_points import refine
from study_guided_sam_mask import bounding_crop, improvement, quality
from study_guided_sam_tiles import fuse, predict


def combine(base, local, edge):
    shared_additions = ~base & local & edge
    shared_removals = base & ~local & ~edge
    return {
        "additions_agree": base | shared_additions,
        "removals_agree": base & ~shared_removals,
        "both_agree": (base | shared_additions) & ~shared_removals,
    }


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for filename, digest in plan["hashes"].items():
        if sha256(filename) != digest:
            raise ValueError(f"Frozen input changed: {filename}")
    process, start = psutil.Process(), monotonic()

    def guard():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Consensus exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Consensus exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)

    def proposals(rgb, guide):
        area = bounding_crop(guide)
        source, mask = rgb[area], guide[area]
        whole = predict(predictor, source, mask)
        if whole is None:
            raise ValueError("Missing global proposal")
        tiled = fuse(source, whole, predictor, guard)[0]["tiles_majority"]
        local, _ = refine(predictor, source, mask, tiled, guard)
        masks = {**local, **combine(tiled, local["local"], local["edge_points"])}
        return area, masks

    frozen = read_json(Path(plan["previous_result"]))
    witnesses = {(row["object_id"],row["guide"]):row["variants"] for row in frozen["records"]}
    records, last = [], None
    with torch.inference_mode():
        for row in load_cases(read_json(Path(plan["confirmation"]))):
            guard()
            if last != row["object_id"]:
                rgb, labels = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            area, masks = proposals(rgb, guide)
            initial = quality(guide, labels)
            features = reference_features(labels, guide)
            variants = {}
            for name, mask in masks.items():
                final = guide.copy()
                final[area] = mask
                counts = quality(final, labels)
                witness = witnesses[row["object_id"],row["guide"]].get(name)
                if witness and any(witness[key] != value for key,value in counts.items()):
                    raise ValueError(f"Frozen witness changed: {name}")
                variants[name] = {**counts, "reduction": improvement(initial, counts),
                                  "finest": boundary_scores(final, features)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "baseline":initial,"variants":variants,"truth_sha256":row["truth_sha256"],
                            "gesture_sha256":row["gesture_mask_sha256"]})
            print(f"{len(records)}/16 completed",flush=True)
        del rgb, labels, guide, final, features, masks
        case = plan["diagnostic"]
        shape = (6959,4639)
        rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area, masks = proposals(rgb,guide)
        x0,y0,_,_ = case["view"]
        fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
        crop = np.s_[y0+fy0:y0+fy1,x0+fx0:x0+fx1]
        dy,dx = area[0].start,area[1].start
        focus = np.s_[crop[0].start-dy:crop[0].stop-dy,crop[1].start-dx:crop[1].stop-dx]
        with Image.open(plan["draft"]) as image:
            target = np.asarray(image)[fy0:fy1,fx0:fx1]
        draft_missing = (target==255) & ~guide[crop]
        arm = {}
        for name,proposal in masks.items():
            local = proposal[focus]
            arm[name] = {"missing_recovered":int((local&draft_missing).sum()),
                         "background_added":int((local&~guide[crop]&(target==0)).sum())}
            if name in frozen["diagnostic"]["variants"] and arm[name] != frozen["diagnostic"]["variants"][name]:
                raise ValueError(f"Frozen arm diagnostic changed: {name}")
    summary = {}
    for name in records[0]["variants"]:
        paired = [row["variants"][name] for row in records]
        values = [row["reduction"] for row in paired if row["reduction"] is not None]
        differences = [row["variants"][name]["reduction"]-row["variants"]["tiled"]["reduction"]
                       for row in records if row["variants"][name]["reduction"] is not None]
        fine = [r["finest"]["thin_retained"]/r["finest"]["thin_total"] for r in paired if r["finest"]["thin_total"]]
        summary[name] = {"median_reduction":median(values),"median_paired_delta":median(differences),
                         "gestures_at_85":sum(x>=.85 for x in values),"regressions_vs_gesture":sum(x<0 for x in values),
                         "losses_vs_tiled":sum(x<0 for x in differences),"thin_retained_median":median(fine)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"missing":int(draft_missing.sum()),"variants":arm},
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
