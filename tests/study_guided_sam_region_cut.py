"""Test coarse graph cuts with SAM proposals and source-color evidence."""
from datetime import datetime, timezone
from pathlib import Path
from time import monotonic

import networkx as nx
import numpy as np
from PIL import Image
import psutil

from click_segmentation import sha256,write_json
from evaluate_guided_cutout_confirmation import load_cases
from evaluate_guided_cutout_independent import measure_arm
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate,raster,read_object
from study_guided_native_score_calibration import masks_from_cache
from study_guided_occlusion_brackets import metrics,summarize
from study_guided_sam_details import reference_features
from study_guided_sam_mask import quality

SIDE=112
STRENGTHS=(.35,1.0)


def minimum_cut(preference, rgb, smoothness):
    """Positive unary terms favor foreground. Small color differences discourage a cut."""
    height,width=preference.shape
    graph=nx.DiGraph()
    count=height*width
    source,sink=count,count+1
    for iy in range(height):
        for ix in range(width):
            node=iy*width+ix
            value=float(preference[iy,ix])
            graph.add_node(node)
            if value>0:
                graph.add_edge(source,node,capacity=value)
            elif value<0:
                graph.add_edge(node,sink,capacity=-value)
            for dy,dx in ((1,0),(0,1)):
                y,x=iy+dy,ix+dx
                if y>=height or x>=width:
                    continue
                delta=rgb[iy,ix]-rgb[y,x]
                weight=smoothness*np.exp(-30*float(delta@delta))
                other=y*width+x
                graph.add_edge(node,other,capacity=weight)
                graph.add_edge(other,node,capacity=weight)
    graph.add_nodes_from((source,sink))
    _,(foreground,_)=nx.minimum_cut(graph,source,sink,flow_func=nx.algorithms.flow.preflow_push)
    return np.fromiter((idx in foreground for idx in range(count)),dtype=bool,count=count).reshape(preference.shape)


def build_preference(rgb, guide, seed, majority):
    core=~dilate(~(guide&seed&majority),2)
    outside=~dilate(guide|seed|majority,6)
    if core.sum()<16 or outside.sum()<16:
        return None
    ids=np.minimum((rgb*8).astype(np.int32),7)
    bins=(ids[:,:,0]*8+ids[:,:,1])*8+ids[:,:,2]
    fg=np.bincount(bins[core],minlength=512)+1
    bg=np.bincount(bins[outside],minlength=512)+1
    colors=np.clip(np.log((fg/fg.sum())/(bg/bg.sum())),-3,3)
    preference=1.5*(2*seed.astype(np.float32)-1)+.6*(2*majority.astype(np.float32)-1)
    preference+=.4*(2*guide.astype(np.float32)-1)+.8*colors[bins]
    preference[core]=10
    preference[outside]=-10
    return preference


def propose(rgb,guide,seed,majority,guard):
    height,width=guide.shape
    dims=tuple(max(1,round(x*SIDE/max(width,height))) for x in (width,height))
    small_rgb=np.asarray(Image.fromarray(rgb).resize(dims,Image.Resampling.BOX)).astype(np.float32)/255
    def coarse(mask):
        return np.asarray(Image.fromarray(mask.astype(np.uint8)*255).resize(dims,Image.Resampling.BOX))>=128
    small_guide,small_seed,small_majority=map(coarse,(guide,seed,majority))
    unary=build_preference(small_rgb,small_guide,small_seed,small_majority)
    out={}
    for weight in STRENGTHS:
        guard()
        key=f"cut_{weight:g}"
        if unary is None:
            out[key]=seed
            continue
        labels=minimum_cut(unary,small_rgb,weight)
        # Leave unchanged native detail in cells where the coarse cut makes no edit.
        add=Image.fromarray(np.uint8(labels&~small_seed)*255).resize((width,height),Image.Resampling.BILINEAR)
        remove=Image.fromarray(np.uint8(small_seed&~labels)*255).resize((width,height),Image.Resampling.BILINEAR)
        out[key]=(seed | (np.asarray(add)>127)) & (np.asarray(remove)<=127)
    return out,unary is not None


def run():
    raw=Path("docs/validation/raw")
    plan_path=raw/"b5-guided-sam-weak-native-plan-v001-20261126T132332Z.json"
    cache_path=raw/"b5-guided-orientation-consistency-result-v001-20261126T183923Z.json"
    result_path=raw/"b5-guided-sam-weak-native-result-v001-20261126T132332Z.json"
    plan=read_json(plan_path)
    cache=read_json(cache_path)
    known=read_json(result_path)
    arm_path=max(Path("build-patch_detection").glob("independent-qualification-preflight-*.json"))
    arm=read_json(arm_path)
    for key in ("confirmation","historical","draft"):
        if sha256(plan[key])!=plan["hashes"][plan[key]]:
            raise ValueError("Frozen input changed")
    groups={"current":load_cases(read_json(Path(plan["confirmation"]))),
            "historical":read_json(Path(plan["historical"]))["records"]}
    start,process=monotonic(),psutil.Process()
    def guard():
        if monotonic()-start>600 or psutil.virtual_memory().percent>=92 or process.memory_info().rss>4*1024**3:
            raise RuntimeError("Graph-cut study exceeded time or RAM budget")
    records={}
    for group,rows in groups.items():
        entries=records[group]=[]
        for row,record,witness in zip(rows,cache["records"][group],known["records"][group],strict=True):
            guard()
            if (row["truth_sha256"],row["gesture_mask_sha256"])!=(witness["truth_sha256"],witness["gesture_sha256"]):
                raise ValueError("Case identities differ")
            rgb,truth=read_object([row])
            guide=raster(row)
            cached=masks_from_cache(record,guide.shape)
            seed=cached["weak_single"]
            initial=quality(guide,truth)
            features=reference_features(truth,guide)
            base=metrics(seed,truth,initial,features)
            if initial!=witness["before"] or base!=witness["variants"]["weak_single"]:
                raise ValueError("Cached mask does not match witness")
            masks,applied=propose(rgb,guide,seed,cached["majority"],guard)
            variants={"seed":base,"native_guarded":witness["variants"]["native_guarded"],
                      **{key:metrics(value,truth,initial,features) for key,value in masks.items()}}
            entries.append({**{key:witness[key] for key in ("image","object_id","guide","truth_sha256","gesture_sha256")},
                            "before":initial,"variants":variants,"applied":applied,"cache_sha256":record["cache_sha256"]})
            print(group,len(entries),applied,flush=True)
            del masks,rgb,truth,guide,cached,seed,features
    def solve_arm(which,rgb,guide):
        cached=masks_from_cache(cache["arm_9539"],guide.shape)
        if which=="seed":
            return cached["weak_single"]
        proposals,_=propose(rgb,guide,cached["weak_single"],cached["majority"],guard)
        return proposals[which]
    arm_result={key:measure_arm(arm,lambda r,g:solve_arm(key,r,g)) for key in ("seed","cut_0.35","cut_1")}
    if arm_result["seed"]["result"]!={k:known["arm_9539"]["variants"]["weak_single"][k] for k in ("missing","false_added")}:
        raise ValueError("Cached arm result does not match witness")
    stamp=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output=raw/f"b5-guided-sam-region-cut-v001-{stamp}.json"
    write_json(output,{"schema_version":1,"created_utc":stamp,"script_sha256":sha256(__file__),"cache_index_sha256":sha256(cache_path),
                       "witness_sha256":sha256(result_path),"arm_plan_sha256":sha256(arm_path),
                       "coarse_max_side":SIDE,"pairwise_strengths":STRENGTHS,"reference_used_in_prediction":False,
                       "reserved_test_opened":False,"records":records,"arm_9539":arm_result,
                       "summary":{group:summarize(rows,tuple(rows[0]["variants"])) for group,rows in records.items()},
                       "seconds":monotonic()-start})
    print(output,flush=True)


if __name__=="__main__":
    run()
