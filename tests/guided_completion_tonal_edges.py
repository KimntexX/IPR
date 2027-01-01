"""Use alternate tone views for the native edge pass of a neutral proposal."""

import numpy as np
from PIL import Image

from guided_completion_photometry import LUMA, encode_view
from guided_completion_regional import compare_regions
from guided_cutout_completion import REACH, complete, connected_growth, native_refine, probabilities
from study_guided_cutout_cnn import dilate


EDGE_VIEWS = ("neutral","exposure","shadows","agreement")


def agreement_in_shadows(neutral, exposure, shadows, luma):
    agreement = (exposure == shadows) & (luma < .12)
    return np.where(agreement,exposure,neutral)


def run_tonal_edges(model, linear, neutral, guide, probe, device, threshold, budget):
    confidence = probabilities(model,neutral,guide,device,budget)
    coarse = complete(confidence,guide,threshold)
    scope = dilate(coarse & ~guide,12)
    reach = dilate(guide,REACH)

    def fine_contour(pixels):
        if not scope.any():
            return coarse
        refined = native_refine(probe,pixels,coarse)
        return connected_growth(guide,np.where(scope,refined,coarse)&reach)

    neutral_fine = fine_contour(neutral)
    veto = np.zeros_like(guide)
    if np.any(neutral_fine & ~guide):
        background,_,_ = compare_regions(neutral,guide,neutral_fine)
        veto = np.asarray(Image.fromarray(background).resize(guide.shape[::-1],Image.Resampling.NEAREST))

    def check_membership(mask):
        return connected_growth(guide,mask & ~veto)

    yield "neutral",neutral,confidence,check_membership(neutral_fine)
    alternates = []
    for name in ("exposure","shadows"):
        budget()
        pixels = encode_view(linear,name)
        fine = fine_contour(pixels)
        alternates.append(fine)
        yield name,pixels,confidence,check_membership(fine)
    budget()
    fused = agreement_in_shadows(neutral_fine,*alternates,linear @ LUMA)
    yield "agreement",neutral,confidence,check_membership(fused)
