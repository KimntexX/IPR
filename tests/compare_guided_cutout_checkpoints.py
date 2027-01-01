"""Compare the two frozen guided-cutout checkpoints on newly collected gestures."""

import argparse
from datetime import datetime, timezone
import html
from pathlib import Path
import statistics
import time

import numpy as np
from PIL import Image
import torch

from click_segmentation import sha256, write_json
from export_guided_cutout_user_guides import collect
from guided_cutout_cnn import GuidedCutout
from prepare_guided_cutout import overlay, read_json
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import predict, raster, read_object


def load_model(spec, device):
    path = Path(spec["path"])
    if sha256(path) != spec["sha256"]:
        raise ValueError(f"Checkpoint changed: {path}")
    state = torch.load(path, map_location="cpu", weights_only=True)
    if state["step"] != spec["step"] or state["overview_context"] is not True:
        raise ValueError(f"Unexpected checkpoint configuration: {path}")
    model = GuidedCutout(use_context=True)
    model.load_state_dict(state["model"])
    return model.to(device).eval()


def evaluate(gestures, models, device, assets):
    cards, records = [], []
    for row in gestures:
        rgb, labels = read_object([row])
        guide = raster(row)
        truth, known = labels == 255, labels != 128
        scores = {"guide": measure(guide, truth, known)}
        images = [("Guide seul", guide)]
        for name, model in models.items():
            started = time.perf_counter()
            def budget():
                if time.perf_counter() - started > 90:
                    raise TimeoutError(f"Inference exceeded budget: {row['object_id']}")
            prediction = predict(model, rgb, guide, device, budget)
            scores[name] = measure(prediction, truth, known)
            images.append((name, prediction))
        images.append(("Référence relue", truth))
        photo = Image.fromarray(rgb)
        photo.thumbnail((780, 780))
        panels = []
        for i, (title, mask) in enumerate(images):
            small = np.asarray(Image.fromarray(mask).resize(photo.size, Image.Resampling.NEAREST))
            filename = f"{row['object_id']}-{row['guide']}-{i}.jpg"
            overlay(np.asarray(photo), small).save(assets / filename, quality=92)
            panels.append(f'<figure><figcaption>{title}</figcaption><img loading="lazy" src="{filename}"></figure>')
        caption = html.escape(f"{Path(row['image']).name} · {row['guide']} · {row['category']}")
        cards.append(f"<article><h2>{caption}</h2><section>{''.join(panels)}</section></article>")
        records.append({**row, "scores": scores})
    (assets / "index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>Gestes manuels · IPR</title>'
        '<style>body{background:#212630;color:#eee;font:16px system-ui;margin:20px}'
        'section{display:grid;grid-template-columns:repeat(4,1fr);gap:12px}figure{margin:0}img{width:100%}</style>'
        '<h1>Comparaison des gestes manuels</h1>' + "".join(cards) + "</html>", encoding="utf-8")
    return records


def compare(plan_path, assets, result):
    plan = read_json(plan_path)
    worklist = Path(plan["worklist"])
    if sha256(worklist) != plan["worklist_sha256"]:
        raise ValueError("Gesture worklist changed")
    work = read_json(worklist)
    gestures, missing = collect(work, Path(work["catalogs"]["gestures"]["annotations"]))
    if missing or len(gestures) != plan["expected_gestures"]:
        raise ValueError(f"{len(gestures)} gestures available, {len(missing)} pending")
    if result.exists() or assets.exists():
        raise FileExistsError("Comparison output already exists")
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    device = torch.device("cuda")
    models = {name: load_model(spec, device) for name, spec in plan["checkpoints"].items()}
    assets.mkdir(parents=True, exist_ok=False)
    records = evaluate(gestures, models, device, assets)
    summary = {}
    for kind in sorted({r["guide"] for r in records}):
        pairs = [r["scores"] for r in records if r["guide"] == kind]
        summary[kind] = {
            "objects": len(pairs),
            "median_scores": {name: {metric: statistics.median(p[name][metric] for p in pairs)
                                   for metric in ("iou", "boundary_f_2px", "boundary_f_5px")}
                              for name in pairs[0]},
            "below_guide": {name: sum(p[name]["iou"] < p["guide"]["iou"] for p in pairs) for name in models},
        }
    write_json(result, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "summary": summary, "records": records})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "assets", "result"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    compare(args.plan, args.assets, args.result)
