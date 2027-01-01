"""Fixed tone views for the experimental guided-completion detector."""

import numpy as np


LUMA = np.array([.2126390059,.7151686788,.0721923154],dtype=np.float32)
REC2020_TO_SRGB = np.array([
    [1.660491002, -.587641139, -.072849863],
    [-.124550475, 1.132899897, -.008349422],
    [-.018150763, -.100578898, 1.118729661],
],dtype=np.float32)
VIEWS = ("neutral","exposure","shadows","black_level")


def decode_srgb(rgb):
    normalized = rgb.astype(np.float32)/255
    return np.where(normalized <= .04045,normalized/12.92,((normalized+.055)/1.055)**2.4)


def rec2020_to_linear_srgb(rgb):
    return rgb @ REC2020_TO_SRGB.T


def tone_view(linear, name):
    if name=="neutral":
        return linear
    if name=="exposure":
        return linear * np.float32(2**1.5)
    if name=="shadows":
        luma = np.maximum(linear @ LUMA,0)
        gain = 1+1.8/(1+(luma/.12)**2)
        return linear*gain[:,:,None]
    if name=="black_level":
        return linear+.018
    raise ValueError(f"Unknown tone view: {name}")


def encode_view(linear, name):
    adjusted = tone_view(linear,name)
    limited = adjusted.clip(0,1)
    srgb = np.where(limited <= .0031308,limited*12.92,1.055*limited**(1/2.4)-.055)
    return np.rint(srgb*255).astype(np.uint8)
