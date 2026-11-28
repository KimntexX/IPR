"""Diagnostic contraction along stable image transitions, at native pixel size."""
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
from PIL import Image

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_independent import bracketed_boundary_scores
from study_guided_sam_mask import quality, improvement


def directed_proposal(features, mask, radius=24, half_window=6):
    """Propose one inward crossing per stable scanline, or abstain."""
    selected = np.zeros_like(mask)
    if features.shape[:2] != mask.shape:
        raise ValueError("Image and mask geometry differ")
    prefix = np.pad(features.cumsum(axis=1, dtype=np.float32), ((0,0),(1,0),(0,0)))
    contrast = np.zeros(mask.shape, dtype=np.float32)
    centers = np.arange(half_window, mask.shape[1]-half_window)
    delta = (prefix[:,centers+half_window] + prefix[:,centers-half_window] - 2*prefix[:,centers])/half_window
    contrast[:,centers] = np.linalg.norm(delta,axis=-1)
    displacements = np.zeros(mask.shape,dtype=np.uint8)
    ys, xs = np.nonzero(mask[:,:-1] & ~mask[:,1:])
    for y,x in zip(ys,xs,strict=True):
        edge=x+1
        start=edge-radius
        if start<half_window or edge+half_window>=mask.shape[1]:
            continue
        if not mask[y,start-half_window:edge].all() or mask[y,edge:edge+half_window].any():
            continue
        candidates = contrast[y,start:edge-1]
        best = int(np.argmax(candidates))
        score = float(candidates[best])
        if score >= .025 and score >= 1.25*float(contrast[y,edge]):
            displacements[y,edge] = edge - (start+best)
    for y,x in zip(*np.nonzero(displacements),strict=True):
        neighbors = displacements[max(0,y-3):y+4,max(0,x-5):x+6]
        dy,dx = np.nonzero(neighbors)
        shifts = neighbors[dy,dx].astype(int)
        shift = int(displacements[y,x])
        consistent = np.abs(shifts-shift)<=3
        if np.unique(dy[consistent]).size >= 4:
            selected[y,x-shift:x]=True
    return selected


def removals(features, mask):
    along_x = directed_proposal(features,mask) | directed_proposal(features[:,::-1],mask[:,::-1])[:,::-1]
    transposed = features.transpose(1,0,2)
    along_y = (directed_proposal(transposed,mask.T)
               | directed_proposal(transposed[:,::-1],mask.T[:,::-1])[:,::-1]).T
    return along_x, along_y


def main():
    directory = Path("build-patch_detection/guided-9539-residual-map")
    source = directory / "diagnostic.npz"
    with np.load(source) as item:
        rgb, labels, guide, seed = (item[k] for k in ("image","labels","guide","result"))
    rgb_float = rgb.astype(np.float32)/255.
    luma = rgb_float @ np.array([.2126,.7152,.0722], dtype=np.float32)
    chroma = np.stack((rgb_float[:,:,0]-rgb_float[:,:,1],rgb_float[:,:,1]-rgb_float[:,:,2]),axis=-1)
    masks = {"guide":guide,"seed":seed}
    for kind, features in (("luma",luma[:,:,None]),("luma_chroma",np.concatenate((luma[:,:,None],chroma),axis=2))):
        x,y = removals(features,seed)
        masks[kind+"_one_axis"] = seed & ~(x|y)
        masks[kind+"_two_axes"] = seed & ~(x&y)
    windows = {"all":np.s_[:,:],"upper":np.s_[:182,285:],"dark":np.s_[270:,:150]}
    measurements = {}
    for name,mask in masks.items():
        windows_metrics = {}
        for key,window in windows.items():
            truth = labels[window]
            baseline, after = quality(guide[window],truth),quality(mask[window],truth)
            windows_metrics[key] = {"errors":after,"correction":improvement(baseline,after)}
        brackets = bracketed_boundary_scores(mask,labels,max_gap=24)
        measurements[name] = {"regions":windows_metrics,"brackets_at_24":brackets,
                              "changed_from_seed":int((seed!=mask).sum())}
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    path = Path("docs/validation/raw") / f"b5-guided-arm-edge-contraction-v001-{stamp}.json"
    write_json(path,{"schema_version":1,"created_utc":stamp,"input_sha256":sha256(source),
                     "script_sha256":sha256(__file__),"scope":"Exploratory native arm crop, provisional reference",
                     "reference_used_in_prediction":False,"independent_predictions":0,
                     "radius_px":24,"half_window_px":6,"minimum_contrast":.025,"contrast_ratio":1.25,
                     "results":measurements})
    print(path)
    for name,m in measurements.items():
        print(name,m["regions"],sum(s["single_crossing"] for s in m["brackets_at_24"].values()))


if __name__ == "__main__":
    main()
