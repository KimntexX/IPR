"""Train and evaluate local contour displacement on frozen B5 gestures."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image, ImageEnhance
import psutil

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from guided_contour_displacement import OFFSETS, fit_weights, propose, training_rows
from prepare_guided_cutout import read_json
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import dilate, raster, read_object
from study_guided_cutout_geodesic import summaries


def validate_edits(original, updated):
    edited = original != updated
    radius = int(OFFSETS[-1])
    if np.any(edited & ~(dilate(original, radius) & dilate(~original, radius))):
        raise ValueError("Displacement escaped the maximum contour band")
    return edited


def diagnostic(case, assets, candidates):
    width, height = case["size"]
    raw = np.memmap(case["rgb"], dtype=np.uint8, mode="r", shape=(height, width, 3))
    guide = np.memmap(case["guide"], dtype=np.bool_, mode="r", shape=(height, width))
    ipr = np.memmap(case["ipr"], dtype=np.bool_, mode="r", shape=(height, width))
    x0, y0, x1, y1 = case["roi"]
    roi = np.s_[y0:y1, x0:x1]
    color = ImageEnhance.Brightness(Image.fromarray(np.array(raw[roi]))).enhance(1.65)
    grey = color.convert("L").convert("RGB")
    rows, facts = [], {}

    def save(name, caption, image):
        image.thumbnail((1100, 800))
        image.save(assets / f"{name}.jpg", quality=94)
        rows.append(f'<figure><figcaption>{caption}</figcaption><img src="{name}.jpg"></figure>')

    save("source", "Photo éclaircie pour examiner les bords", color.copy())
    for name, label in (("guide", "Tracé utilisateur"), ("ipr", "Affinage IPR"),
                        ("contrast", "Déplacement par contraste"), ("learned", "Déplacement appris")):
        start = monotonic()
        mask = guide if name == "guide" else ipr if name == "ipr" else propose(raw, guide, candidates[name])
        debug = Image.composite(color, grey, Image.fromarray(mask[roi]).convert("L"))
        save(name, label, debug)
        facts[name] = {"roi_added": int(np.count_nonzero(mask[roi] & ~guide[roi])),
                       "roi_removed": int(np.count_nonzero(~mask[roi] & guide[roi])),
                       "seconds_including_preview": monotonic() - start}
    (assets / "index.html").write_text(
        '<!doctype html><meta charset="utf-8"><title>6V1A9539 · Déplacement du contour</title>'
        '<style>body{font:16px system-ui;background:#212830;color:#eee;margin:24px}'
        'main{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:20px}'
        'figure{margin:0}img{width:100%}</style><h1>6V1A9539</h1>'
        '<p>Cas diagnostic. Même rendu pour les variantes, avec correction d’objectif. '
        'La correction d’aberration chromatique est désactivée sur ce rendu. '
        'La référence du bras est en attente de relecture.</p><main>'
        + "".join(rows) + "</main>", encoding="utf-8")
    return facts


def run(plan_path, result):
    if result.exists():
        raise FileExistsError(result)
    plan = read_json(plan_path)
    for path, digest in plan["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Frozen input changed: {path}")
    setup_path = Path(plan["training"])
    setup = read_json(setup_path)
    train, missing = collect(setup, Path(setup["annotations"]), "train")
    if missing or len(train) != setup["expected_gestures"]:
        raise ValueError("Missing training gestures")
    held = plan["held_leakage_groups"]
    train = [r for r in train if r["leakage_group"] not in held]
    cases = load_cases(read_json(Path(plan["confirmation"])))
    for field in ("capture_id", "source_sha256", "leakage_group"):
        if {r[field] for r in cases} & {r[field] for r in train}:
            raise ValueError(f"Training and confirmation share {field}")
    if any("6V1A9539" in Path(r["image"]).stem.upper() for r in train):
        raise ValueError("The diagnostic scene cannot appear in training")
    baseline = read_json(Path(plan["ipr_baseline"]))
    if baseline["plan_sha256"] != sha256(plan["confirmation"]):
        raise ValueError("Baseline and confirmation plan differ")
    start = monotonic()
    process = psutil.Process()

    def budget():
        if psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4 * 1024**3:
            raise MemoryError("Contour trial exceeded its memory budget")
        if monotonic() - start > plan["max_seconds"]:
            raise TimeoutError("Contour trial exceeded its time budget")

    groups = []
    training_proof = []
    for row in train:
        budget()
        rgb, labels = read_object([row])
        observations = list(training_rows(rgb, raster(row), labels))
        training_proof.append({"image": Path(row["image"]).name, "guide": row["guide"],
                               "gesture_mask_sha256": row["gesture_mask_sha256"],
                               "truth_sha256": row["truth_sha256"], "usable_crossings": len(observations)})
        if observations:
            groups.append(np.asarray(observations))
    if len(groups) < plan["min_training_gestures"]:
        raise ValueError("Too few training gestures with known contour crossings")
    weights = {"contrast": np.asarray(plan["contrast_weights"]), "learned": fit_weights(groups)}
    print(f"Fit on {len(groups)} gestures, {sum(map(len, groups))} usable crossings", flush=True)
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    diag = diagnostic(plan["diagnostic"], assets, weights)
    print("Diagnostic board ready", flush=True)
    witnesses = {(row["object_id"], row["guide"]): row for row in baseline["records"]}
    records = []
    for row in cases:
        budget()
        rgb, labels = read_object([row])
        guide = raster(row)
        known, truth = labels != 128, labels == 255
        witness = witnesses[row["object_id"], row["guide"]]
        if any(row[k] != witness[k] for k in ("truth_sha256", "gesture_mask_sha256")):
            raise ValueError("Confirmation image, guide or reference differs from the baseline")
        raw = measure(guide, truth, known)
        if raw != witness["raw"]:
            raise ValueError("Raw guide measurements differ from the baseline")
        scores = {"ipr": witness["scores"][baseline["candidate"]]}
        for name, coefficients in weights.items():
            budget()
            tick = monotonic()
            mask = propose(rgb, guide, coefficients)
            seconds = monotonic() - tick
            edits = validate_edits(guide, mask)
            outcomes = measure(mask, truth, known)
            scores[name] = {**outcomes, "delta_iou": outcomes["iou"] - raw["iou"],
                            "edited_pixels": int(edits.sum()),
                            "correct_flips": int(np.count_nonzero(edits & known & (mask == truth))),
                            "incorrect_flips": int(np.count_nonzero(edits & known & (mask != truth))),
                            "seconds": seconds}
        records.append({**{k: witness[k] for k in ("object_id", "image", "guide", "truth_sha256",
                                                    "gesture_mask_sha256")}, "raw": raw, "scores": scores})
        print(f"{len(records)}/{len(cases)} {witness['image']} {row['guide']}", flush=True)
    summary = summaries(records, [{"id": name} for name in ("ipr", "contrast", "learned")],
                        plan["material_iou_delta"])
    by_ipr = [{**row, "scores": {name: {**row["scores"][name], "delta_iou":
                      row["scores"][name]["iou"] - row["scores"]["ipr"]["iou"]}
                      for name in weights}} for row in records]
    relative = summaries(by_ipr, [{"id": name} for name in weights], plan["material_iou_delta"])
    for name, types in relative.items():
        for kind, item in types.items():
            rows = [r["scores"] for r in records if kind == "all" or r["guide"] == kind]
            for metric in ("boundary_f_2px", "boundary_f_5px"):
                item[f"median_paired_delta_{metric}"] = median(r[name][metric]-r["ipr"][metric] for r in rows)
    write_json(result, {
        "schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
        "plan_sha256": sha256(plan_path), "training": training_proof,
        "weights": {name: row.tolist() for name, row in weights.items()},
        "max_shift_native_px": int(OFFSETS[-1]), "diagnostic_9539": diag, "photo_9539_scored": False,
        "records": records, "summary_against_raw": summary, "summary_against_ipr": relative,
        "seconds": monotonic() - start, "peak_ram_bytes": getattr(process.memory_info(), "peak_wset", None),
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
