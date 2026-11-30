"""Bridge a narrow concavity along an already observed outline."""

import numpy as np
from PIL import Image

from guided_cutout_completion import REACH, connected_growth
from study_guided_cutout_cnn import dilate


SHAPE_SCALE = 4
SLOPES = (-1.,-.67,-.5,-.33,0.,.33,.5,.67,1.)


def reduce_mask(mask, size, threshold=128):
    layer = Image.fromarray(mask.astype(np.uint8)*255)
    return np.asarray(layer.resize(size,Image.Resampling.BOX))>=threshold


def lift(mask, shape):
    return np.asarray(Image.fromarray(mask).resize(shape[::-1],Image.Resampling.NEAREST))


def bridge_axis(mask, anchors, distance, output, max_gap):
    """Fill a gap along a ray only where the same side follows a selected surface."""
    height,width = mask.shape
    cols = np.arange(width)
    for slope in SLOPES:
        skew = np.rint(cols*slope).astype(np.int32)
        offsets = np.arange(-skew.max(),height-skew.min())
        for offset in offsets:
            yy = offset + skew
            valid = (yy>=0)&(yy<height)
            x = cols[valid]
            if x.size<10:
                continue
            y = yy[valid]
            marked = anchors[y,x]
            if not marked.any():
                continue
            line = mask[y,x]
            edges = np.flatnonzero(line[1:] != line[:-1])+1
            for index in np.flatnonzero(~line[edges]):
                left=edges[index]
                if index+1==len(edges):
                    continue
                right=edges[index+1]
                if not 2<=right-left<=max_gap:
                    continue
                if (left<3 or right+3>x.size or not np.all(line[left-3:left])
                        or not np.all(line[right:right+3])):
                    continue
                if not (marked[max(0,left-4):left].any() or marked[right:right+4].any()):
                    continue
                mid = slice(left,right)
                middle_y,middle_x = y[mid],x[mid]
                if not distance[middle_y,middle_x].all():
                    continue
                # A surface on the same side along most of the gap keeps this
                # from drawing a bridge across a wide empty background.
                supported = False
                for shift in (-5,-3,3,5):
                    inner = middle_y+shift
                    outer = middle_y-shift
                    if inner.min()<0 or inner.max()>=height or outer.min()<0 or outer.max()>=height:
                        continue
                    wall = mask[inner,middle_x] & ~mask[outer,middle_x]
                    supported |= np.count_nonzero(wall)>=.72*wall.size
                if supported:
                    output[middle_y,middle_x] = True


def outline_candidates(guide, verified, confidence, max_gap=160):
    """Bridge gaps up to max_gap native pixels between supported endpoints."""
    if max_gap<8 or max_gap%SHAPE_SCALE:
        raise ValueError("Expected a positive gap in whole coarse pixels")
    h,w = guide.shape
    size = ((w+SHAPE_SCALE-1)//SHAPE_SCALE,(h+SHAPE_SCALE-1)//SHAPE_SCALE)
    anchors = reduce_mask((verified & ~guide)&(confidence>=.8),size)
    if not np.any(anchors):
        return verified.copy()
    coarse = reduce_mask(verified,size)
    near = dilate(coarse,7)
    additions = np.zeros_like(coarse)
    ys,xs = np.nonzero(anchors)
    gap = max_gap//SHAPE_SCALE
    margin = gap+8
    selection = np.s_[max(0,ys.min()-margin):ys.max()+margin+1,max(0,xs.min()-margin):xs.max()+margin+1]
    mask,points,allowed,result = (layer[selection] for layer in (coarse,anchors,near,additions))
    bridge_axis(mask,points,allowed,result,gap)
    bridge_axis(mask.T,points.T,allowed.T,result.T,gap)
    return connected_growth(verified,lift(additions,guide.shape)&dilate(guide,REACH))
