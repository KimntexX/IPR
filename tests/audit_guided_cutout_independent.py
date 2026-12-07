"""Audit manually paired gesture and reference metadata before the locked test."""

import argparse
from pathlib import Path

from prepare_guided_cutout import read_json


def revisions(directory):
    latest = {}
    for metadata in directory.glob("*/annotation.json"):
        row = read_json(metadata)
        key = row["case_id"], row["object_id"]
        if key not in latest or row["revision"] > latest[key]["revision"]:
            latest[key] = row
    return list(latest.values())


def eligible_gesture(row, case, reference, suffix, kind):
    if row["name"] != reference["name"] + " - " + suffix or not row["completed"]:
        return False
    if row["split"] != "test" or (row["source_sha256"] != reference["source_sha256"]
                                  or row["oriented_size"] != reference["oriented_size"]):
        raise ValueError(f"Gesture is not aligned to reserved reference {case}")
    entries = [e for e in row["entries"] if e["kind"] != "click"]
    if not any(e["kind"] == kind and e["label"] == 255 for e in entries):
        raise ValueError(f"Missing {suffix} geometry for reserved case {case}")
    return True


def audit(kit):
    cases = {row["id"]: row for row in read_json(kit/"catalogue.json")["cases"]}
    if any(row["split"] != "test" for row in cases.values()):
        raise ValueError("Independent catalog contains a non-test case")
    gesture_rows = revisions(kit/"annotation")
    references = revisions(kit/"corpus")
    if any(row["case_id"] not in cases for row in gesture_rows+references):
        raise ValueError("Unexpected annotation outside the locked catalog")
    completed, pending = [], []
    for case_id, case in cases.items():
        refs = [row for row in references if row["case_id"] == case_id and row["status"] == "reviewed"
                and row["human_verified"] and row["segmentation_eligible"]]
        if len(refs) > 1:
            raise ValueError(f"More than one reviewed reference in {case_id}")
        if not refs:
            pending.append({"case_id": case_id, "missing": ["reference"]})
            continue
        ref = refs[0]
        if ref["split"] != "test" or ref["leakage_group"] != case["leakage_group"] or ref.get("seed"):
            raise ValueError(f"Reference provenance changed in {case_id}")
        pairs = {}
        for suffix, kind in (("trace", "polygon"), ("peinture", "brush")):
            matching = [row for row in gesture_rows if row["case_id"] == case_id and
                        eligible_gesture(row, case_id, ref, suffix, kind)]
            if len(matching) > 1:
                raise ValueError(f"More than one {suffix} gesture in {case_id}")
            if matching:
                pairs[suffix] = matching[0]
        if len(pairs) != 2:
            pending.append({"case_id": case_id, "missing": sorted({"trace", "peinture"}-pairs.keys())})
            continue
        guidances = sorted(row["truth_sha256"] for row in pairs.values())
        if len(set(guidances + [ref["truth_sha256"]])) != 3:
            raise ValueError(f"Duplicate reference or gesture mask in {case_id}")
        completed.append({"case_id": case_id, "capture_id": case["capture_id"],
                          "leakage_group": case["leakage_group"], "reference": ref, "gestures": pairs})
    return completed, pending


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kit", type=Path)
    args = parser.parse_args()
    ready, missing = audit(args.kit)
    print(f"{len(ready)} paired cases with two gestures; {len(missing)} pending")
    for row in missing:
        print(row["case_id"], ", ".join(row["missing"]))
