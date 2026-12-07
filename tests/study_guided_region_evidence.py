"""Use image-derived SAM regions only where they support local edits."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

from study_guided_cutout_cnn import dilate
from study_guided_image_proposals import run
from study_guided_sam_weak_native import weak_prompt


def local_evidence(core, seed, proposals):
    fg=np.zeros(core.shape,np.float32)
    bg=np.zeros_like(fg)
    counts={"foreground":0,"background":0}
    for proposal in proposals:
        mask=proposal["segmentation"]
        size=int(mask.sum())
        if size<32:
            continue
        shared=int((mask&core).sum())
        foreground=shared/size
        exterior=1-int((mask&seed).sum())/size
        score=float(proposal["predicted_iou"])
        if foreground >= .75 and shared>=32:
            fg[mask]=np.maximum(fg[mask],score*foreground)
            counts["foreground"]+=1
        if exterior >= .95:
            bg[mask]=np.maximum(bg[mask],score*exterior)
            counts["background"]+=1
    return fg,bg,counts


def apply_edits(base,guide,foreground,background,band):
    fg=(foreground>=.60)&(foreground>background+.12)
    bg=(background>=.65)&(background>foreground+.12)
    writable=dilate(base,band)&dilate(~base,band)
    keep_core=~dilate(~(base&guide),12)
    add=fg&writable&dilate(guide,band)
    remove=bg&writable&~keep_core
    return {"weak_single":base,"regions_add":base|add,
            "regions_remove":base&~remove,"regions_both":(base|add)&~remove}


def create_extra(model, plan):
    from sam2.sam2_image_predictor import SAM2ImagePredictor

    predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)

    def edits(rgb,low,guide,props):
        base=weak_prompt(predictor,rgb,guide)
        size=tuple(low.shape[1::-1])
        dims=guide.shape[::-1]

        def down(mask):
            return np.asarray(Image.fromarray(mask).resize(size,Image.Resampling.NEAREST))

        def up(values):
            return np.asarray(Image.fromarray(values).resize(dims,Image.Resampling.BILINEAR))

        core=down(~dilate(~(base&guide),12))
        fg,bg,audit=local_evidence(core,down(base|guide),props)
        return apply_edits(base,guide,up(fg),up(bg),plan["band"]),audit

    return edits


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output,create_extra=create_extra)
