"""Evaluate the frozen guided-cutout candidates against new reviewed references."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

from click_segmentation import sha256, write_json
from export_guided_cutout_user_guides import collect
from prepare_guided_cutout import read_json
from segmentation_training_corpus import CorpusStore
from study_guided_cutout_geodesic import summaries
from study_guided_cutout_junctions import score


def reviewed_targets(preparation):
    catalog = Path(preparation["reference_catalog"])
    store = CorpusStore(catalog, Path(preparation["reference_annotations"]),
                        catalog.parent / "seed-assets")
    accepted, pending = [], []
    for target in preparation["records"]:
        case = store.cases[target["case_id"]]
        rows = store.revisions(target["case_id"])
        revision = next((r for r in rows if r["object_id"] == target["object_id"]), None)
        if not revision or not revision.get("segmentation_eligible") or revision["status"] != "reviewed":
            pending.append(target["image_name"])
            continue
        if (target["source_sha256"] != revision["source_sha256"]
                or target["category"] != revision["category"] or sha256(case["image"]) != target["source_sha256"]
                or sha256(revision["truth"]) != revision["truth_sha256"]):
            raise ValueError(f"Reference identity changed: {target['image_name']}")
        accepted.append({**revision, "image": case["image"], "capture_id": target["capture_id"]})
    return accepted, pending


def load_cases(plan):
    if any(sha256(path) != digest for path, digest in plan["inputs"].items()):
        raise ValueError("Frozen trial input changed")
    preparation = read_json(Path(plan["preparation"]))
    refs, pending = reviewed_targets(preparation)
    if pending:
        raise ValueError(f"{len(pending)} references awaiting review: {', '.join(pending)}")
    gestures, missing = collect({"validation_targets": refs}, Path(preparation["gesture_annotations"]))
    if missing or len(gestures) != plan["expected_gestures"]:
        raise ValueError(f"{len(gestures)} gestures available, {len(missing)} pending")
    development = read_json(Path(plan["development_gestures"]))["records"]
    for field in ("capture_id", "source_sha256", "leakage_group"):
        if {r[field] for r in gestures} & {r[field] for r in development}:
            raise ValueError(f"Development partition overlap: {field}")
    return gestures


def run(plan_path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    gestures = load_cases(plan)
    bands = [read_json(Path(path))["selected"] for path in plan["comparators"]]
    methods = ["8px", "12px", plan["candidate"]]
    results = []
    started = monotonic()
    for gesture in gestures:
        entry = score(gesture, bands, True)
        entry["scores"] = {name: entry["scores"][name] for name in methods}
        entry["truth_sha256"] = gesture["truth_sha256"]
        entry["reference_revision"] = gesture["revision"]
        results.append(entry)
    write_json(output, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "plan_sha256": sha256(plan_path), "candidate": plan["candidate"], "records": results,
                        "summary": summaries(results, [{"id": name} for name in methods], plan["material_iou_delta"]),
                        "seconds": monotonic() - started, "reserved_test_opened": False})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result)
