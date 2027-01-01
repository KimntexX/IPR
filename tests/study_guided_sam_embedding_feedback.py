"""Convert embedding affinity to extra automatic SAM prompt points."""
import argparse
from pathlib import Path

import numpy as np

from study_guided_sam_embedding_affinity import run
from study_guided_sam_multi_proposal import prompt_variants


def spaced_points(values, eligible, count, stride):
    candidates = np.where(eligible, values, -np.inf).copy()
    y, x = np.ogrid[:values.shape[0], :values.shape[1]]
    points = []
    for _ in range(count):
        row, column = np.unravel_index(np.argmax(candidates), candidates.shape)
        if not np.isfinite(candidates[row,column]):
            break
        points.append(((column+.5)*1024/values.shape[1], (row+.5)*1024/values.shape[0]))
        candidates[(x-column)**2 + (y-row)**2 < stride**2] = -np.inf
    return np.array(points, np.float32).reshape(-1,2)


def feedback(predictor, coarse, box, image_vote, gesture, inside, evidence, reliable, threshold):
    pos_pool = inside & (gesture < .25) & (image_vote > .10) & (evidence > threshold)
    neg_pool = inside & (gesture > .75) & (image_vote < .90) & (evidence < -threshold)
    positive = spaced_points(evidence, pos_pool & reliable, 4, 5)
    negative = spaced_points(-evidence, neg_pool & reliable, 4, 5)
    family = next(v for v in prompt_variants(coarse,box) if v[0] == "weak_mask")
    _, mask, points, labels, _ = family
    variants = {}
    baseline, q, _ = predictor.predict(mask_input=mask,point_coords=points,point_labels=labels,
                                        multimask_output=False,return_logits=True)
    if not np.isfinite(baseline).all() or not np.isfinite(q).all():
        raise ValueError("Invalid weak prior")
    variants["weak_single"] = baseline[0]
    for name, foreground, background in (
        ("feedback_add",positive,negative[:0]),
        ("feedback_remove",positive[:0],negative),
        ("feedback_both",positive,negative)):
        n = len(foreground) + len(background)
        if not n:
            variants[name] = baseline[0]
            continue
        coordinates = np.concatenate((points,foreground,background))
        kinds = np.concatenate((labels,np.ones(len(foreground),np.int32),np.zeros(len(background),np.int32)))
        logits,scores,_ = predictor.predict(mask_input=mask,point_coords=coordinates,point_labels=kinds,
                                             multimask_output=False,return_logits=True)
        if not np.isfinite(logits).all() or not np.isfinite(scores).all():
            raise ValueError("Invalid feedback proposal")
        variants[name] = logits[0]
    return variants, {"new_positive":len(positive),"new_negative":len(negative)}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("result",type=Path)
    args = parser.parse_args()
    run(args.plan,args.result,feedback=feedback)
