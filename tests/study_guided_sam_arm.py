"""Measure the fixed 6V1A9539 arm crop without treating its draft as validation."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import numpy as np
from PIL import Image, ImageEnhance
import psutil
import torch

from click_segmentation import sha256, write_json
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate
from study_guided_sam_mask import bounding_crop
from study_guided_sam_tiles import fuse, predict


def figures(directory, photo, initial, masks):
    gray = photo.convert("L").convert("RGB")
    tiles = []
    captions = {"trace": "Tracé", "ipr": "Affinage IPR", "global": "SAM global",
                "tiles_majority": "Tuiles avec vote", "dense": "SAM adapté au geste"}
    for name, mask in masks.items():
        Image.composite(photo, gray, Image.fromarray(mask).convert("L")).save(directory/f"{name}.png")
        difference = np.asarray(gray).copy()
        difference[mask & ~initial] = (0, 224, 242)
        difference[initial & ~mask] = (255, 68, 185)
        Image.fromarray(difference).save(directory/f"{name}-delta.png")
        tiles.append(f'<figure><figcaption>{captions[name]}</figcaption><img src="{name}.png">'
                     f'<img src="{name}-delta.png"></figure>')
    return "".join(tiles)


def run(plan_path, output):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for name, digest in plan["hashes"].items():
        if sha256(name) != digest:
            raise ValueError(f"Frozen input changed: {name}")
    start, process = monotonic(), psutil.Process()

    def budget():
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Arm diagnostic exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3 or torch.cuda.memory_allocated() > 5*1024**3:
            raise MemoryError("Arm diagnostic exceeded process budget")

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml", plan["weights"], device="cuda",
                       apply_postprocessing=False).eval()
    predictor = SAM2ImagePredictor(model, max_hole_area=0, max_sprinkle_area=0)
    case = plan["diagnostic"]
    shape = (6959, 4639)
    rgb = np.memmap(case["rgb"], dtype=np.uint8, mode="r", shape=(*shape, 3))
    guide = np.memmap(case["guide"], dtype=np.bool_, mode="r", shape=shape)
    ipr = np.memmap(case["ipr"], dtype=np.bool_, mode="r", shape=shape)
    x0, y0, x1, y1 = case["view"]
    fx0, fy0, fx1, fy1 = plan["arm_focus_xyxy"]
    focus = np.s_[y0+fy0:y0+fy1, x0+fx0:x0+fx1]
    area = bounding_crop(guide)
    ys, xs = area
    if (focus[0].start < ys.start or focus[0].stop > ys.stop
            or focus[1].start < xs.start or focus[1].stop > xs.stop):
        raise ValueError("Arm view lies outside the whole-object crop")
    local = np.s_[focus[0].start-ys.start:focus[0].stop-ys.start,
                  focus[1].start-xs.start:focus[1].stop-xs.start]
    initial = guide[focus]
    with Image.open(plan["draft"]) as mask:
        reference = np.asarray(mask)[fy0:fy1, fx0:fx1]
    if reference.shape != initial.shape or not set(np.unique(reference)) <= {0,128,255}:
        raise ValueError("Invalid arm draft reference")
    with torch.inference_mode():
        base = predict(predictor, rgb[area], guide[area])
        if base is None:
            raise ValueError("Missing global mask")
        tiled, _ = fuse(rgb[area], base, predictor, budget)
        masks = {"trace": initial, "ipr": ipr[focus], "global": base[local],
                 "tiles_majority": tiled["tiles_majority"][local]}
        if plan.get("decoder"):
            state = torch.load(plan["decoder"], map_location="cpu", weights_only=True)
            model.sam_mask_decoder.load_state_dict(state)
            adapted = predict(predictor, rgb[area], guide[area])
            if adapted is None:
                raise ValueError("Missing adapted mask")
            masks["dense"] = adapted[local]
    missed = (reference == 255) & ~initial
    far = missed & ~dilate(guide[area], 24)[local]
    metrics = {}
    for name, mask in masks.items():
        metrics[name] = {"draft_missing_recovered": int((mask & missed).sum()),
                         "draft_far_recovered": int((mask & far).sum()),
                         "draft_fg_removed": int((~mask & initial & (reference == 255)).sum()),
                         "draft_background_added": int((mask & ~initial & (reference == 0)).sum()),
                         "focus_added": int((mask & ~initial).sum()),
                         "focus_removed": int((~mask & initial).sum())}
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    photo = ImageEnhance.Brightness(Image.fromarray(rgb[focus])).enhance(1.65)
    (assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>6V1A9539 · Bas du bras</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'main{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%;display:block;margin-bottom:8px}</style>'
        '<h1>6V1A9539 · Bas du bras</h1><p>En haut, le masque. En bas, les écarts au tracé '
        'en cyan pour les ajouts et en rose pour les retraits. Le rendu est éclairci pour la lecture. '
        'La référence est provisoire.</p><main>'+figures(assets, photo, initial, masks)+'</main></html>',
        encoding="utf-8")
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "reference_reviewed": False,
                        "missing_draft_count": int(missed.sum()), "missing_draft_far_count": int(far.sum()),
                        "scores": metrics, "seconds": monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
