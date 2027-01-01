"""Audit how much correction can be achieved by selecting whole regions of proposal agreement."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from time import monotonic

import numpy as np
import psutil

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import raster, read_object
from study_guided_sam_mask import improvement, quality


def disagreement_regions(votes, label, unanimous):
    """Group 4-connected constant vote signatures by merging overlapping row intervals."""
    parents, stats, last = [], [], []

    def root(index):
        while parents[index] != index:
            parents[index] = parents[parents[index]]
            index = parents[index]
        return index

    for y, row in enumerate(votes):
        changes = np.flatnonzero(row[1:] != row[:-1])+1
        bounds = np.r_[0,changes,len(row)]
        target = label[y]
        fg_prefix = np.r_[0,np.cumsum(target==255)]
        bg_prefix = np.r_[0,np.cumsum(target==0)]
        current, pos = [], 0
        for left,right in zip(bounds[:-1],bounds[1:]):
            sig = int(row[left])
            if sig in (0,unanimous):
                continue
            index = len(parents)
            parents.append(index)
            stats.append([sig,int(right-left),int(fg_prefix[right]-fg_prefix[left]),
                          int(bg_prefix[right]-bg_prefix[left])])
            while pos < len(last) and last[pos][1] <= left:
                pos += 1
            q = pos
            while q < len(last) and last[q][0] < right:
                _,_,previous_sig,previous_id = last[q]
                if previous_sig == sig:
                    a,b = root(index), root(previous_id)
                    if a != b:
                        # Keep the existing root and merge additive measurements.
                        parents[a] = b
                        for field in range(1,4):
                            stats[b][field] += stats[a][field]
                q += 1
            current.append((left,right,sig,index))
        last = current
    return [values for index,values in enumerate(stats) if parents[index]==index]


def regional_oracle(guide, masks, labels, minimums, seed_bit):
    if len(masks) >= 32 or labels.shape != guide.shape or any(m.shape != guide.shape for m in masks):
        raise ValueError("Expected up to 31 aligned mask proposals")
    votes = guide.astype(np.uint32)
    for index,mask in enumerate(masks,1):
        votes |= mask.astype(np.uint32) << index
    unanimous = (1 << (len(masks)+1))-1
    fixed = {"missing":int(((labels==255)&(votes==0)).sum()),
             "false_added":int(((labels==0)&(votes==unanimous)).sum())}
    regions = disagreement_regions(votes,labels,unanimous)
    scores = {}
    for minimum in minimums:
        missing,fp,edited = fixed["missing"],fixed["false_added"],0
        for bits,size,real_fg,real_bg in regions:
            seed = bool(bits & seed_bit)
            keep_fg = seed if size < minimum or real_fg == real_bg else real_fg > real_bg
            fp += real_bg if keep_fg else 0
            missing += real_fg if not keep_fg else 0
            edited += size if keep_fg != seed else 0
        scores[str(minimum)] = {"missing":missing,"false_added":fp,"changed_vs_seed":edited}
    return scores, {"count":len(regions), "area":sum(r[1] for r in regions),
                    "below_16px":sum(r[1]<16 for r in regions),"below_64px":sum(r[1]<64 for r in regions)}


def run(plan_path, output):
    if output.exists():
        raise FileExistsError(output)
    plan = read_json(plan_path)
    for file,digest in plan["hashes"].items():
        if sha256(file) != digest:
            raise ValueError(f"Frozen input changed: {file}")
    joint = read_json(Path(plan["joint_result"]))
    lookup = {(r["object_id"],r["guide"]):r for r in joint["records"]}
    records,last,start = [],None,monotonic()
    process = psutil.Process()
    for row in load_cases(read_json(Path(plan["confirmation"]))):
        if monotonic()-start > plan["max_seconds"] or psutil.virtual_memory().percent >= 92:
            raise RuntimeError("Region audit exceeded time or RAM budget")
        if process.memory_info().rss > 4*1024**3:
            raise MemoryError("Region audit exceeded process budget")
        if row["object_id"] != last:
            _,labels = read_object([row])
            last = row["object_id"]
        guide = raster(row)
        oracle = lookup[row["object_id"],row["guide"]]
        if sha256(oracle["mask_cache"]) != oracle["mask_cache_sha256"]:
            raise ValueError("Prediction cache changed")
        if (row["truth_sha256"],row["gesture_mask_sha256"]) != (oracle["truth_sha256"],oracle["gesture_sha256"]):
            raise ValueError("Reference or guide disagrees with the coverage audit")
        with np.load(oracle["mask_cache"],allow_pickle=False) as data:
            y0,y1,x0,x1 = data["area"]
            area = np.s_[y0:y1,x0:x1]
            dims = tuple(data["shape"])
            names = sorted(k for k in data.files if k.startswith(("sam_","cascade_")))
            masks = [np.unpackbits(data[k],count=np.prod(dims)).reshape(dims).astype(bool) for k in names]
        seed_bit = 1 << (names.index("sam_tiles_majority")+1)
        full_before = quality(guide,labels)
        crop_before = quality(guide[area],labels[area])
        outside = {name:full_before[name]-crop_before[name] for name in full_before}
        estimates,regions = regional_oracle(guide[area],masks,labels[area],plan["minimum_region"],seed_bit)
        for values in estimates.values():
            for name,count in outside.items():
                values[name] += count
            values["reduction"] = improvement(full_before,values)
        perfect = oracle["estimates"]["joint_ceiling"]
        if any(s["missing"]+s["false_added"] < perfect["missing"]+perfect["false_added"] for s in estimates.values()):
            raise ValueError("Region oracle cannot exceed pixel-wise coverage bound")
        records.append({"image":Path(row["image"]).name,"object_id":row["object_id"],"guide":row["guide"],
                        "regions":regions,"baseline":full_before,"oracle":estimates,
                        "pixel_ceiling":perfect["reduction"],"truth_sha256":row["truth_sha256"],
                        "gesture_sha256":row["gesture_mask_sha256"]})
        print(f"{len(records)}/16",flush=True)
    summary = {}
    for minimum in records[0]["oracle"]:
        reductions = [r["oracle"][minimum]["reduction"] for r in records if r["oracle"][minimum]["reduction"] is not None]
        summary[minimum] = {"median_reduction":median(reductions),"gestures_at_85":sum(x>=.85 for x in reductions)}
    write_json(output,{"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                       "plan_sha256":sha256(plan_path),"records":records,"summary":summary,
                       "blind_set_opened":False,"seconds":monotonic()-start})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result)
