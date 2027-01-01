"""Contextual foreground completion followed by a native-resolution edge pass."""

from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image
import torch
from torch.nn import functional as F

from study_guided_cutout_cnn import dilate, feature_planes, tensor


NATIVE_TILE = 512
SCALE = 4
REACH = 96


def cut(guide, center, radius, aspect, angle):
    """Remove an elliptical cap and return the observed part of the guide."""
    y, x = np.ogrid[:guide.shape[0], :guide.shape[1]]
    a, b = y - center[0], x - center[1]
    u = a * np.cos(angle) + b * np.sin(angle)
    v = b * np.cos(angle) - a * np.sin(angle)
    return guide & ((u / radius)**2 + (v / (radius * aspect))**2 > 1)


def reduction(rgb, guide):
    height, width = guide.shape
    size = ((width + SCALE - 1)//SCALE, (height + SCALE - 1)//SCALE)
    color = np.asarray(Image.fromarray(rgb).resize(size, Image.Resampling.BOX))
    coverage = Image.fromarray(guide.astype(np.uint8)*255).resize(size, Image.Resampling.BOX)
    return color, np.asarray(coverage) >= 128


def training_sample(rgb, labels, guide):
    color, small_guide = reduction(rgb, guide)
    size = small_guide.shape[::-1]
    # Only blocks unambiguously labelled foreground or background contribute.
    fg = np.asarray(Image.fromarray((labels == 255).astype(np.uint8)*255).resize(size, Image.Resampling.BOX))
    bg = np.asarray(Image.fromarray((labels == 0).astype(np.uint8)*255).resize(size, Image.Resampling.BOX))
    target = np.where(fg == 255, 255, np.where(bg == 255, 0, 128)).astype(np.uint8)
    return feature_planes(color, small_guide), target


def completion_loss(logits, target, guide, valid):
    active = valid & ~guide & (target != 128)
    truth = target == 255
    loss = F.binary_cross_entropy_with_logits(logits, truth.to(logits.dtype), reduction="none")
    weights = torch.where(truth, 1.5, 1.)
    return (loss * weights * active).sum() / (weights * active).sum().clamp_min(1)


def probabilities(model, rgb, guide, device, check):
    """Merge coarse tiles in a common image grid with context on each side."""
    color, small = reduction(rgb, guide)
    height, width = small.shape
    active = dilate(small, REACH//SCALE) & ~small
    result = np.zeros_like(small, dtype=np.float32)
    core, halo = 96, 32
    for y in range(0, height, core):
        for x in range(0, width, core):
            h, w = min(core, height-y), min(core, width-x)
            if not active[y:y+h, x:x+w].any():
                continue
            check()
            y0, x0 = max(0, y-halo), max(0, x-halo)
            y1, x1 = min(height, y+core+halo), min(width, x+core+halo)
            region = np.s_[y0:y1, x0:x1]
            pads = ((max(0, halo-y), max(0, y+core+halo-height)),
                    (max(0, halo-x), max(0, x+core+halo-width)))
            features = feature_planes(np.pad(color[region], (*pads, (0, 0)), mode="edge"),
                                      np.pad(small[region], pads, mode="edge"))
            with torch.inference_mode():
                score = model(tensor(features, device)[None]).sigmoid()[0, 0]
                result[y:y+h,x:x+w] = score[halo:halo+h,halo:halo+w].cpu().numpy()
    return np.asarray(Image.fromarray(result).resize(guide.shape[::-1], Image.Resampling.BILINEAR))


def connected_growth(guide, eligible):
    """Keep additions reachable from the original foreground at four neighbours."""
    grown = guide.copy()
    yy, xx = np.nonzero(eligible & ~guide)
    h, w = guide.shape
    if not yy.size:
        return grown
    y0, y1 = max(0, yy.min()-1), min(h, yy.max()+2)
    x0, x1 = max(0, xx.min()-1), min(w, xx.max()+2)
    patch = np.s_[y0:y1, x0:x1]
    allowed = eligible[patch]
    work = grown[patch]
    for _ in range(REACH * 2):
        expanded = work.copy()
        expanded[1:] |= work[:-1]
        expanded[:-1] |= work[1:]
        expanded[:, 1:] |= work[:, :-1]
        expanded[:, :-1] |= work[:, 1:]
        changed = expanded & allowed & ~work
        if not changed.any():
            break
        work |= changed
    return grown


def complete(score, guide, threshold):
    return connected_growth(guide, (score >= threshold) & dilate(guide, REACH))


def native_refine(probe, rgb, guide):
    with TemporaryDirectory() as folder:
        base = Path(folder)
        rgb.tofile(base/"rgb")
        guide.tofile(base/"guide")
        height, width = guide.shape
        subprocess.run([str(probe), str(width), str(height), str(base/"rgb"),
                        str(base/"guide"), str(base/"refined")],
                       check=True, capture_output=True, timeout=30)
        raw = np.fromfile(base/"refined", dtype=np.bool_)
        return raw.reshape(guide.shape)
