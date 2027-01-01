"""Prepare frozen native cutout guides from reviewed development references."""

import argparse
from collections import Counter
from datetime import datetime, timezone
import hashlib
import html
import json
from pathlib import Path
import random

import numpy as np
from PIL import Image

from click_segmentation import read_rgb, sha256, write_json
from segmentation_annotation import rasterize


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def audit_partitions(train, validation, inventory):
    blocked = [row for row in inventory if row["role"] in
               {"locked_test", "quarantined_reserved_event"}]
    for key in ("capture_id", "leakage_group", "source_sha256"):
        groups = [{row[key] for row in cohort} for cohort in (train, validation)]
        forbidden = {row[key] for row in blocked if row.get(key)}
        if groups[0] & groups[1] or (groups[0] | groups[1]) & forbidden:
            raise ValueError(f"Partition overlap on {key}")
    if any(row["split"] != split or not row.get("reviewer")
           for split, rows in (("train", train), ("validation", validation)) for row in rows):
        raise ValueError("Expected reviewed train and validation references")
    if len({row["object_id"] for row in train + validation}) != len(train) + len(validation):
        raise ValueError("Duplicate object ID")


def approximate_entries(foreground, seed):
    """Row envelope with displaced vertices, and short disconnected paint strokes."""
    rng = random.Random(seed)
    ys, xs = np.nonzero(foreground)
    if not len(xs):
        raise ValueError("Empty reference foreground")
    height, width = foreground.shape
    left, top, right, bottom = xs.min(), ys.min(), xs.max(), ys.max()
    span = max(int(right-left+1), int(bottom-top+1))
    strength = rng.uniform(.025, .055)

    def normal(x, y):
        return [float(np.clip(x/width, 0, 1-1e-7)), float(np.clip(y/height, 0, 1-1e-7))]

    sides = [[], []]
    for band in np.array_split(np.arange(top, bottom+1), min(8, bottom-top+1)):
        region_y, region_x = np.nonzero(foreground[band[0]:band[-1]+1, left:right+1])
        if not len(region_x):
            continue
        for x, side in zip((region_x.min(), region_x.max()), sides):
            side.append(normal(left+x+rng.uniform(-1, 1)*strength*span,
                               band[0]+np.median(region_y)+rng.uniform(-1, 1)*strength*span))
    points = sides[0]+sides[1][::-1]
    if len(points) < 3:
        margin = max(2, strength*span)
        points = [normal(x, y) for x, y in ((left-margin, top-margin), (right+margin, top-margin),
                                            (right+margin, bottom+margin), (left-margin, bottom+margin))]
    outline = [{"kind": "polygon", "points": points, "label": 255}]
    strokes = []
    # Limit the spatial extent of each stroke and leave intentional gaps.
    for band in np.array_split(np.arange(len(ys)), min(4, len(ys))):
        index = rng.choice(band)
        x, y = xs[index], ys[index]
        radius = max(.00005, min(.1, (.035+strength)*span/max(width, height)))
        strokes.append({"kind": "brush", "points": [normal(x, y),
                        normal(x+rng.uniform(-.14,.14)*span, y+rng.uniform(-.09,.09)*span)],
                        "radius": radius, "label": 255})
    return {"trace": outline, "paint": strokes}, strength


def overlay(rgb, mask, known=None):
    image = rgb.copy()
    image[mask] = (.56*image[mask]+.44*np.array([0, 215, 238])).astype(np.uint8)
    if known is not None:
        image[~known] = (.56*image[~known]+.44*np.array([255, 164, 58])).astype(np.uint8)
    return Image.fromarray(image)


def prepare(args):
    train, validation = (read_json(path)["objects"] for path in (args.train, args.validation))
    inventory = read_json(args.inventory)["event_overlay"]
    audit_partitions(train, validation, inventory)
    args.assets.mkdir(parents=True, exist_ok=False)
    records, cards = [], []
    for row in sorted(train+validation, key=lambda item: (item["split"], item["source_sha256"], item["object_id"])):
        object_id = row["object_id"]
        if sha256(row["image"]) != row["source_sha256"] or sha256(row["truth"]) != row["truth_sha256"]:
            raise ValueError(f"Source or reference changed for {object_id}")
        rgb, meta = read_rgb(row["image"], 640)
        with Image.open(row["truth"]) as image:
            if image.mode != "L" or list(image.size) != row["oriented_size"] or list(image.size) != meta["oriented_source_size"]:
                raise ValueError(f"Native reference mismatch for {object_id}")
            truth = np.array(image)
            thumb = np.array(image.resize((rgb.shape[1], rgb.shape[0]), Image.Resampling.NEAREST))
        if not np.isin(truth, [0, 128, 255]).all():
            raise ValueError(f"Invalid reference labels for {object_id}")
        known = truth != 128
        foreground = truth == 255
        seed = int(hashlib.sha256(object_id.encode()).hexdigest()[:12], 16)
        guides, strength = approximate_entries(foreground, seed)
        figures = [("Photo", Image.fromarray(rgb)), ("Référence", overlay(rgb, thumb == 255, thumb != 128))]
        for kind, entries in guides.items():
            mask, _, _ = rasterize(tuple(row["oriented_size"]), entries)
            prediction = np.asarray(mask) == 255
            intersection = int(np.count_nonzero(prediction & foreground))
            added = int(np.count_nonzero(prediction & known & ~foreground))
            missing = int(np.count_nonzero(~prediction & foreground))
            if not prediction.any() or not added+missing:
                raise ValueError(f"Degenerate guide {object_id}/{kind}")
            figures.append((kind, overlay(rgb, np.asarray(mask.resize((rgb.shape[1], rgb.shape[0]), Image.Resampling.NEAREST)) == 255)))
            records.append({"object_id": object_id, "revision": row["revision"], "split": row["split"],
                            "category": row["category"], "capture_id": row["capture_id"], "leakage_group": row["leakage_group"],
                            "image": row["image"], "truth": row["truth"], "native_size": row["oriented_size"],
                            "source_sha256": row["source_sha256"], "truth_sha256": row["truth_sha256"],
                            "guide": kind, "origin": "synthetic_from_reference", "seed": seed, "strength": strength,
                            "entries": entries, "guide_raster_sha256": hashlib.sha256(mask.tobytes()).hexdigest(),
                            "added": added, "missing": missing, "ignored": int(truth.size-np.count_nonzero(known)),
                            "guide_iou": intersection/(intersection+added+missing)})
        panels = []
        for idx, (title, image) in enumerate(figures):
            name = f"{object_id}-{idx}.jpg"
            image.save(args.assets/name, quality=90)
            panels.append(f'<figure><figcaption>{title}</figcaption><img loading="lazy" src="{name}"></figure>')
        title = html.escape(f'{row["split"]} · {Path(row["image"]).name} · {row["category"]} · {row["name"]}')
        cards.append(f'<article><h2>{title}</h2><div>{"".join(panels)}</div></article>')
    (args.assets/"index.html").write_text(
        '<!doctype html><html lang="fr"><meta charset="utf-8"><title>B5 · Guides de détourage</title>'
        '<style>body{font:16px system-ui;color:#eee;background:#222830;margin:24px}h2{font-size:17px}'
        'article div{display:grid;grid-template-columns:repeat(4,1fr);gap:12px}figure{margin:0}img{width:100%}'
        'article{margin-bottom:25px}</style><h1>Guides de détourage</h1>'
        '<p>Cyan pour le masque. Orange pour les pixels incertains de la référence.</p>'
        + "".join(cards) + "</html>", encoding="utf-8")
    write_json(args.output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
               "inputs": {str(path): sha256(path) for path in (args.train,args.validation,args.inventory)},
               "code": {Path(__file__).name: sha256(__file__), "segmentation_annotation.py":
                        sha256(Path(__file__).with_name("segmentation_annotation.py"))},
               "native_grid": "EXIF-oriented image, label 128 ignored in reference",
               "guide_difficulty": "Continuous randomized displacement/radius; measured raw-guide IoU per object",
               "train_categories": dict(Counter(row["category"] for row in train)),
               "expansion_candidates": [r for r in inventory if r["role"] == "training_expansion_candidate"],
               "reserved_test_opened": False, "training_started": False, "records": records})
    print(f"{len(records)} guides, {len(cards)} references")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("train", "validation", "inventory", "assets", "output"):
        parser.add_argument(name, type=Path)
    prepare(parser.parse_args())
