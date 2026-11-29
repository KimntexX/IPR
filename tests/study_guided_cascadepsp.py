"""Compare the official CascadePSP weights on IPR's existing development gestures."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
import sys
from time import monotonic
from types import ModuleType

import numpy as np
import psutil
import torch
from PIL import Image

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_details import boundary_scores, reference_features
from study_guided_sam_mask import bounding_crop, improvement, quality


def upstream(package_dir):
    # Load only inference modules. The released package initializer imports a downloader.
    package = ModuleType("segmentation_refinement")
    package.__path__ = [str(package_dir.resolve())]
    sys.modules[package.__name__] = package
    from segmentation_refinement.eval_helper import process_high_res_im, process_im_single_pass
    from segmentation_refinement.models.psp.pspnet import RefinementModule

    return RefinementModule, process_im_single_pass, process_high_res_im


def refine(rgb, guide, model, global_pass, full_pass, device, side):
    image = torch.from_numpy(np.ascontiguousarray(rgb)).to(device=device,dtype=torch.float32).permute(2,0,1)[None]/255
    means = torch.tensor([.485,.456,.406],device=device)[None,:,None,None]
    deviations = torch.tensor([.229,.224,.225],device=device)[None,:,None,None]
    image = (image-means)/deviations
    mask = torch.from_numpy(np.ascontiguousarray(guide)).to(device=device,dtype=torch.float32)[None,None]*2-1
    for name, stage in (("global",global_pass),("global_local",full_pass)):
        probabilities = stage(model,image,mask,side)[0,0]
        if tuple(probabilities.shape) != guide.shape or not torch.isfinite(probabilities).all():
            raise ValueError("Invalid CascadePSP output")
        yield name, (probabilities>=.5).cpu().numpy()


def run(plan_path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    begin, process = monotonic(), psutil.Process()
    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.cuda.reset_peak_memory_stats()
    memory = 0

    def budget():
        nonlocal memory
        memory = max(memory, process.memory_info().rss)
        if monotonic()-begin > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("CascadePSP exceeded time or RAM budget")
        if memory > 4*1024**3 or torch.cuda.max_memory_allocated() > 5*1024**3:
            raise MemoryError("CascadePSP exceeded process budget")

    Module, global_pass, full_pass = upstream(Path(plan["package"]))
    released = torch.load(plan["weights"],map_location="cpu",weights_only=True)
    if not all(k.startswith("module.") and isinstance(v,torch.Tensor) for k,v in released.items()):
        raise ValueError("Unexpected state dictionary in release")
    model = Module()
    model.load_state_dict({k.removeprefix("module."):v for k,v in released.items()},strict=True)
    del released
    model.eval().to(device)
    model.register_forward_pre_hook(lambda _model,_args: budget())
    rows = load_cases(read_json(Path(plan["confirmation"])))
    source = read_json(Path(plan["sam_baseline"]))
    lookup = {(r["object_id"],r["guide"]):r["variants"]["tiled"] for r in source["records"]}
    records, last = [], None
    with torch.inference_mode():
        for row in rows:
            budget()
            if last != row["object_id"]:
                rgb, truth = read_object([row])
                last = row["object_id"]
            guide = raster(row)
            area = bounding_crop(guide)
            reference = reference_features(truth,guide)
            initial = quality(guide,truth)
            variants = {"sam_tiled":lookup[row["object_id"],row["guide"]]}
            for name, mask in refine(rgb[area],guide[area],model,global_pass,full_pass,device,plan["side"]):
                full = guide.copy()
                full[area] = mask
                result = quality(full,truth)
                variants[name] = {**result,"reduction":improvement(initial,result),
                                  "detail":boundary_scores(full,reference)}
            records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                            "truth_sha256":row["truth_sha256"],"gesture_sha256":row["gesture_mask_sha256"],
                            "baseline":initial,"variants":variants})
            print(f"{len(records)}/{len(rows)}",flush=True)
        del rgb, truth, reference, full, guide
        case = plan["diagnostic"]
        shape = (6959,4639)
        rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
        guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
        area = bounding_crop(guide)
        x0,y0,_,_ = case["view"]
        fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
        crop = np.s_[y0+fy0:y0+fy1,x0+fx0:x0+fx1]
        dy,dx = area[0].start,area[1].start
        focus = np.s_[crop[0].start-dy:crop[0].stop-dy,crop[1].start-dx:crop[1].stop-dx]
        with Image.open(plan["draft"]) as image:
            draft = np.asarray(image)[fy0:fy1,fx0:fx1]
        missing = (draft==255) & ~guide[crop]
        arm = {"sam_tiled":source["diagnostic"]["variants"]["tiled"]}
        for name,proposal in refine(rgb[area],guide[area],model,global_pass,full_pass,device,plan["side"]):
            mask = proposal[focus]
            arm[name] = {"missing_recovered":int((mask&missing).sum()),
                         "background_added":int((mask&~guide[crop]&(draft==0)).sum())}
    summary = {}
    for name in records[0]["variants"]:
        results = [r["variants"][name] for r in records]
        values = [r["reduction"] for r in results if r["reduction"] is not None]
        fine = [r["detail"]["thin_retained"]/r["detail"]["thin_total"] for r in results if r["detail"]["thin_total"]]
        summary[name] = {"median_reduction":median(values),"gestures_at_85":sum(v>=.85 for v in values),
                         "regressions":sum(v<0 for v in values),"thin_retained_median":median(fine)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "arm":{"reference_reviewed":False,"missing":int(missing.sum()),"variants":arm},
                       "blind_set_opened":False,"peak_ram_bytes":memory,
                       "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"seconds":monotonic()-begin})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
