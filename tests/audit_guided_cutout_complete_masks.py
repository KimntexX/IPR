"""Compare known complete masks and the optimistic bounds on aligned gestures."""
import argparse
from collections import Counter
from datetime import datetime,timezone
from pathlib import Path
from statistics import median

from click_segmentation import sha256,write_json
from prepare_guided_cutout import read_json
from study_guided_sam_mask import improvement


def scores(record):
    return {k:record[k] for k in ("missing","false_added")}


def identity(row):
    return row["object_id"],row["guide"],row["truth_sha256"],row["gesture_sha256"]


def outline(cohort, plans):
    by_case = {}
    for arm in plans:
        rows = read_json(Path(arm["path"]))["records"]
        if isinstance(rows, dict):
            rows = rows[cohort]
        for row in rows:
            key = identity(row)
            initial = scores(row.get("before",row.get("baseline")))
            leaf = by_case.setdefault(key,{"image":row["image"],"object_id":key[0],"guide":key[1],
                                           "truth_sha256":key[2],"gesture_sha256":key[3],"before":initial,
                                           "candidates":{},"bounds":{}})
            if initial != leaf["before"]:
                raise ValueError("Noncomparable input rows")
            for group, field in (("candidates","masks"),("bounds","bounds")):
                for variant in arm.get(field,[]):
                    record = row.get("variants",row.get("estimates"))[variant]
                    leaf[group][f'{arm["name"]}:{variant}'] = scores(record)
            if arm.get("individual_proposals"):
                leaf["candidates"].update({f'multi:{p["id"]}':scores(p) for p in row["proposals"]})
    counts = {len(row["candidates"]) for row in by_case.values()}
    if len(by_case) != 16 or len(counts) != 1 or min(counts) < 12:
        raise ValueError(f"Incomplete input coverage: {len(by_case)}, {counts}")
    for row in by_case.values():
        releases = {**row["candidates"],"guide":row["before"]}
        baseline = row["before"]
        rank = lambda kv: (sum(kv[1].values()),kv[0])
        name, best = min(releases.items(), key=rank)
        goal = sum(baseline.values())*.15
        row["selected_by_truth"] = {"model":name,**best,"reduction":improvement(baseline,best),
                                    "extra_correction_to_85":max(0,sum(best.values())-int(goal))}
        for field in ("bounds","candidates"):
            for value in row[field].values():
                value["reduction"] = improvement(baseline,value)
        row["unavoidable_missing_with_any_single_mask"] = min(x["missing"] for x in releases.values())
        row["unavoidable_background_with_any_single_mask"] = min(x["false_added"] for x in releases.values())
    result = list(by_case.values())
    target = [row["selected_by_truth"] for row in result]
    before_total = sum(sum(row["before"].values()) for row in result)
    after_total = sum(row["missing"]+row["false_added"] for row in target)
    return result,{
        "gestures":len(target),"candidate_count":next(iter(counts)),
        "median":median(r["reduction"] for r in target),
        "pooled":1-after_total/before_total,
        "at_85":sum(r["reduction"]>=.85 for r in target),
        "regressions":sum(r["reduction"]<0 for r in target),
        "absolute_remaining_missing":sum(r["missing"] for r in target),
        "absolute_remaining_background":sum(r["false_added"] for r in target),
        "winning_masks":dict(Counter(r["model"] for r in target)),
    }


def run(plan, output):
    data = read_json(plan)
    for path,digest in data["hashes"].items():
        if sha256(path) != digest:
            raise ValueError(f"Evidence changed: {path}")
    results,summary = {},{}
    for name,cohort in data["cohorts"].items():
        results[name],summary[name] = outline(name,cohort)
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan),"records":results,"summary":summary,
                       "truth_based_selection_only":True,"reserved_test_opened":False})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    cmd=parser.parse_args()
    run(cmd.plan,cmd.result)
