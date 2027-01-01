"""Compare completion pixels to local foreground and background anchors."""

import numpy as np
from PIL import Image

from guided_cutout_completion import REACH, connected_growth, reduction
from study_guided_cutout_classical import box_sum
from study_guided_cutout_cnn import dilate


CHANNEL_WEIGHTS = np.array([1.,1.,.32,.35],dtype=np.float32)
SPREAD_FLOOR = np.array([.09,.09,.18,.055],dtype=np.float32)


def appearance(rgb):
    color = rgb.astype(np.float32)
    log = np.log(color+6.)
    luma = np.log(color @ np.array([.2126,.7152,.0722],np.float32)+6.)
    residual = np.abs(luma-box_sum(luma,2)/25)
    texture = box_sum(residual,2)/25
    return np.stack((log[:,:,0]-log[:,:,1], log[:,:,2]-log[:,:,1], luma, texture),axis=2)


def preference(features, foreground, background, radius):
    """Positive means closer to foreground in units of local spread."""
    masses = [box_sum(mask.astype(np.float32),radius) for mask in (foreground,background)]
    reliable = (masses[0]>=24)&(masses[1]>=24)
    scales = [mass.clip(min=1) for mass in masses]
    distances = [np.zeros(foreground.shape,np.float32) for _ in range(2)]
    for i in range(features.shape[2]):
        signal = features[:,:,i]
        local = []
        for mask,mass in zip((foreground,background),scales):
            mean = box_sum(signal*mask,radius)/mass
            variance = box_sum(signal**2*mask,radius)/mass - mean**2
            local.append((mean,np.maximum(variance,0)))
        spread = np.sqrt(local[0][1]+local[1][1]+SPREAD_FLOOR[i]**2)
        for distance,(mean,_) in zip(distances,local):
            distance += CHANNEL_WEIGHTS[i] * np.minimum(np.abs(signal-mean)/spread,8)
    value = (distances[1]-distances[0])/(distances[1]+distances[0]+.5)
    return value,reliable


def compare_regions(rgb, guide, proposed):
    color,seed = reduction(rgb,guide)
    coverage = Image.fromarray(proposed.astype(np.uint8)*255)
    outer = np.asarray(coverage.resize(seed.shape[::-1],Image.Resampling.BOX))>=128
    foreground = ~dilate(~seed,2)
    background = ~dilate(outer,2)
    features = appearance(color)
    near,near_known = preference(features,foreground,background,28)
    wide,wide_known = preference(features,foreground,background,48)
    definite_bg = near_known & wide_known & (near < -.18) & (wide < -.18)
    positive = ((near_known & (near > .12) & (~wide_known | (wide >= -.05)))
                | (wide_known & (wide > .12) & (~near_known | (near >= -.05))))
    strong_fg = near_known & wide_known & (near > .18) & (wide > .18)
    return definite_bg,positive,strong_fg


def recover_weak_extension(guide, verified, foreground, confidence):
    """Expand from accepted additions through foreground-like pixels near the guide."""
    near_added = dilate((verified & ~guide) & (confidence>=.8),32)
    eligible = foreground & near_added & dilate(guide,REACH)
    return {
        "rescue_confidence":connected_growth(verified,eligible & (confidence>=.42)),
        "rescue_appearance":connected_growth(verified,eligible),
    }


def verify_regional(rgb, guide, proposed, confidence, rescue=False):
    if not np.any(proposed & ~guide):
        result = {"regional_veto":guide.copy(),"regional_support":guide.copy()}
        if rescue:
            result.update(rescue_confidence=guide.copy(),rescue_appearance=guide.copy())
        return result
    bad,good,strong = compare_regions(rgb,guide,proposed)
    size = guide.shape[::-1]
    veto = np.asarray(Image.fromarray(bad).resize(size,Image.Resampling.NEAREST))
    support = np.asarray(Image.fromarray(good).resize(size,Image.Resampling.NEAREST))
    safe = proposed & ~veto
    supported = safe & (support | (confidence>=.89))
    result = {"regional_veto":connected_growth(guide,safe),
              "regional_support":connected_growth(guide,supported)}
    if rescue:
        foreground = np.asarray(Image.fromarray(strong).resize(size,Image.Resampling.NEAREST))
        result.update(recover_weak_extension(guide,result["regional_veto"],foreground,confidence))
    return result
