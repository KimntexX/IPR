"""Balance the four possible initial-mask/target classes in native refinement."""
import argparse
from pathlib import Path

import torch
from torch.nn import functional as F

from guided_cutout_cnn import boundary_loss
from study_guided_native_sam_refiner import run


def balanced_edit_loss(mask, edge, labels, base, active):
    known=(labels!=128)&active
    desired=labels==255
    base=base>=.5
    pixel=F.binary_cross_entropy_with_logits(mask, desired.to(mask.dtype), reduction="none")
    weights=torch.zeros((),dtype=mask.dtype,device=mask.device)
    loss=torch.zeros_like(weights)
    for before in (False,True):
        for after in (False,True):
            kind=known&(base==before)&(desired==after)
            count=kind.sum()
            importance=2. if before==after else 1.
            effective=(count>0).to(mask.dtype)*importance
            loss+=effective*(pixel*kind).sum()/count.clamp_min(16)
            weights+=effective
    return loss/weights.clamp_min(1)+.3*boundary_loss(edge,labels,active)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("plan",type=Path)
    p.add_argument("output",type=Path)
    args=p.parse_args()
    run(args.plan,args.output,loss_function=balanced_edit_loss)
