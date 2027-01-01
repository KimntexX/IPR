"""Render the CascadePSP comparison on the fixed diagnostic crop of 6V1A9539."""
import argparse
from pathlib import Path

import numpy as np
import torch
from PIL import Image, ImageEnhance

from click_segmentation import sha256
from prepare_guided_cutout import read_json
from study_guided_cascadepsp import refine, upstream
from study_guided_sam_mask import bounding_crop


def review(plan_path, results_path, output):
    plan = read_json(plan_path)
    results = read_json(results_path)
    if results["plan_sha256"] != sha256(plan_path):
        raise ValueError("Results use a different plan")
    for file,digest in plan["hashes"].items():
        if sha256(file) != digest:
            raise ValueError(f"Frozen input changed: {file}")
    Module, global_pass, full_pass = upstream(Path(plan["package"]))
    device = torch.device("cuda")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    state = torch.load(plan["weights"],map_location="cpu",weights_only=True)
    model = Module()
    model.load_state_dict({name.removeprefix("module."):value for name,value in state.items()},strict=True)
    del state
    model.eval().to(device)

    case = plan["diagnostic"]
    shape = (6959,4639)
    rgb = np.memmap(case["rgb"],dtype=np.uint8,mode="r",shape=(*shape,3))
    guide = np.memmap(case["guide"],dtype=np.bool_,mode="r",shape=shape)
    area = bounding_crop(guide)
    x,y,_,_ = case["view"]
    fx0,fy0,fx1,fy1 = plan["arm_focus_xyxy"]
    crop = np.s_[y+fy0:y+fy1,x+fx0:x+fx1]
    dy,dx = area[0].start,area[1].start
    focus = np.s_[crop[0].start-dy:crop[0].stop-dy,crop[1].start-dx:crop[1].stop-dx]
    with Image.open(plan["draft"]) as image:
        draft = np.asarray(image)[fy0:fy1,fx0:fx1]
    initial = guide[crop]
    photo = ImageEnhance.Brightness(Image.fromarray(rgb[crop])).enhance(1.65)
    gray = photo.convert("L").convert("RGB")
    output.mkdir(parents=True,exist_ok=False)
    photo.save(output/"source.png")
    trail = Image.composite(photo,gray,Image.fromarray(initial).convert("L"))
    trail.save(output/"trace.png")
    with torch.inference_mode():
        for name,prediction in refine(rgb[area],guide[area],model,global_pass,full_pass,device,plan["side"]):
            mask = prediction[focus]
            counts = {"missing_recovered":int((mask&(draft==255)&~initial).sum()),
                      "background_added":int((mask&~initial&(draft==0)).sum())}
            if counts != results["arm"]["variants"][name]:
                raise ValueError("Diagnostic differs from recorded results")
            Image.composite(photo,gray,Image.fromarray(mask).convert("L")).save(output/f"{name}.png")
            delta = np.array(gray)
            delta[mask & ~initial] = (0, 224, 242)
            delta[initial & ~mask] = (255, 68, 185)
            Image.fromarray(delta).save(output/f"{name}-delta.png")
    captions = (("source","Rendu éclairci pour la lecture"),("trace","Tracé initial"),
                ("global","CascadePSP global"),("global_local","CascadePSP global et natif"),
                ("global-delta","Écarts au tracé, passe globale"),("global_local-delta","Écarts au tracé, passe native"))
    figures = "".join(f'<figure><figcaption>{caption}</figcaption><img src="{file}.png"></figure>'
                      for file,caption in captions)
    (output/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>6V1A9539 · CascadePSP</title>'
        '<style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}'
        'main{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:12px}'
        'figure{margin:0}img{width:100%}</style><h1>6V1A9539 · Bas du bras</h1>'
        '<p>Ajouts en cyan, retraits en rose. La référence du bras reste provisoire.</p>'
        '<main>'+figures+'</main></html>',encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("plan","result","output"):
        parser.add_argument(field,type=Path)
    args = parser.parse_args()
    review(args.plan,args.result,args.output)
