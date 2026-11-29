"""Export separately saved user gestures against frozen corpus references."""

import argparse
from datetime import datetime, timezone
from pathlib import Path

from PIL import Image

from click_segmentation import sha256, write_json
from prepare_guided_cutout import read_json
from segmentation_annotation import rasterize


def collect(worklist, annotations, split="validation"):
    if split not in {"train", "validation"}:
        raise ValueError(f"Unexpected gesture split: {split}")
    latest = {}
    for path in annotations.glob("*/annotation.json"):
        row = read_json(path)
        object_id = row["object_id"]
        if object_id not in latest or row["revision"] > latest[object_id]["revision"]:
            latest[object_id] = row

    targets = worklist["training_targets" if split == "train" else "validation_targets"]
    references = {row["case_id"]: row for row in targets}
    if len(references) != len(targets) or any(row["split"] != split for row in targets):
        raise ValueError("Expected one reference per photo in the requested split")
    records = {}
    kinds = {"trace": "polygon", "peinture": "brush"}
    for row in latest.values():
        reference = references.get(row["case_id"])
        name = row["name"].rsplit("-", 1)[-1].strip().casefold()
        if name == "pinceau":
            name = "peinture"
        if reference is None or name not in kinds:
            raise ValueError(f"Unexpected gesture case or name: {row['case_id']} / {name}")
        key = (row["case_id"], name)
        if key in records:
            raise ValueError(f"Several gestures for the same target and name: {key}")
        if (row["source_sha256"] != reference["source_sha256"]
                or row["oriented_size"] != reference["oriented_size"]
                or sha256(reference["image"]) != reference["source_sha256"]
                or sha256(reference["truth"]) != reference["truth_sha256"]
                or sha256(row["truth"]) != row["truth_sha256"]):
            raise ValueError("Gesture or reference provenance changed")
        entries = [e for e in row["entries"] if e["kind"] != "click"]
        if not any(e["kind"] == kinds[name] and e["label"] == 255 for e in entries):
            raise ValueError(f"{name} is missing its main inclusion gesture")
        if any(e["label"] not in {0, 255} or
               (e["kind"] != kinds[name] and (e["kind"], e["label"]) != ("brush", 0))
               for e in entries):
            raise ValueError(f"{name} has unexpected mask edits")
        mask, _, _ = rasterize(tuple(row["oriented_size"]), entries)
        with Image.open(row["truth"]) as saved:
            if saved.mode != "L" or saved.size != mask.size or saved.tobytes() != mask.tobytes():
                raise ValueError("Saved gesture differs from its rasterized geometry")
        if mask.getextrema()[1] != 255:
            raise ValueError("Empty gesture")
        result = {k:reference[k] for k in ("object_id","revision","category","capture_id","leakage_group",
                                           "image","truth","source_sha256","truth_sha256")}
        records[key] = {**result, "native_size":reference["oriented_size"], "split":split,
                        "guide":"trace" if name=="trace" else "paint", "origin":"user_freehand",
                        "entries":entries,"gesture_name":row["name"],"gesture_object_id":row["object_id"],
                        "gesture_revision":row["revision"],"gesture_mask_sha256":row["truth_sha256"]}
    missing = [{"case_id":key,"name":name} for key in references for name in kinds if (key,name) not in records]
    return [records[k] for k in sorted(records)], missing


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("worklist","annotations","output"):
        parser.add_argument(name,type=Path)
    parser.add_argument("--split", choices=("train", "validation"), default="validation")
    args = parser.parse_args()
    if not args.annotations.is_dir():
        parser.error("Annotation directory missing")
    records, missing = collect(read_json(args.worklist),args.annotations,args.split)
    if records:
        write_json(args.output, {"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                  "worklist_sha256":sha256(args.worklist),"records":records,"missing":missing})
    print(f"{len(records)} gestures exported, {len(missing)} pending")
