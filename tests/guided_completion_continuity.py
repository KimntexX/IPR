"""Check a completion edge across a short weak interval between visible anchors."""

import numpy as np

from guided_completion_segment_gate import verify_segments
from guided_contour_displacement import OFFSETS, contour_tracks, crossing_features
from guided_cutout_completion import REACH, connected_growth


def chroma_on_sides(rgb, track, direction):
    y, x, _ = track.T
    first_inside = x - (direction < 0)
    signatures = []
    for side in (1, -1):
        # Use separate averages on the two sides. Log chroma is approximately
        # invariant to a multiplicative change of illumination inside a shadow.
        distances = np.arange(2, 8) if side > 0 else np.arange(3, 9)
        columns = first_inside[:, None] + (side * direction[:, None])*distances
        samples = rgb[y[:, None],columns.clip(0,rgb.shape[1]-1)]
        mean = samples.mean(axis=1)
        log_rgb = np.log(mean + 6.)
        signatures.append(log_rgb - log_rgb.mean(axis=1,keepdims=True))
    return np.stack(signatures,axis=1)


def bridge_intervals(track, strong, signature, max_gap):
    """Accept only bounded gaps supported by both foreground and background appearance."""
    support = strong & (np.convolve(strong.astype(np.int8),np.ones(5,dtype=np.int8),"same") >= 3)
    anchors = np.flatnonzero(support)
    accepted = support.copy()
    for left,right in zip(anchors[:-1],anchors[1:]):
        gap = right-left-1
        if not 0 < gap <= max_gap:
            continue
        where = np.arange(left+1,right)
        t = (where-left)/(right-left)
        expected = signature[left] + t[:,None,None]*(signature[right]-signature[left])
        difference = np.max(np.abs(signature[where]-expected),axis=-1)
        center = track[left,1] + t*(track[right,1]-track[left,1])
        stable = ((difference[:,0] <= .18) & (difference[:,1] <= .22)
                  & (np.abs(track[where,1]-center) <= 20))
        if stable.sum() >= .75*gap:
            accepted[where[stable]] = True
    return accepted


def transfer_strips(rgb, guide, proposed, output, max_gap):
    for track in contour_tracks(proposed):
        y,x,_ = track.T
        direction = np.where(proposed[y,x],1,-1)
        features,sites = crossing_features(rgb,proposed,track)
        center = len(OFFSETS)//2
        short,wide,within = features[:,center,:3].T
        peak = np.where(sites & (np.abs(OFFSETS)<=6),features[:,:,0],0).max(axis=1)
        strong = (short >= .024) & (short >= .68*peak) & (wide >= .028) & (short >= .75*within)
        if np.count_nonzero(strong) < 3:
            continue
        appearance = chroma_on_sides(rgb,track,direction)
        # Existing parts of the guide may also anchor a neighbouring extension.
        rows = np.flatnonzero(bridge_intervals(track,strong,appearance,max_gap))
        first = x[rows] - (direction[rows]<0)
        columns = first[:,None] + direction[rows,None]*np.arange(REACH+1)
        in_frame = (columns >= 0) & (columns < guide.shape[1])
        samples = columns.clip(0,guide.shape[1]-1)
        yy = y[rows]
        from_edge = np.logical_and.accumulate(in_frame & proposed[yy[:,None],samples],axis=1)
        reaches = from_edge & guide[yy[:,None],samples]
        for i in np.flatnonzero(reaches.any(axis=1)):
            output[yy[i],samples[i,:reaches[i].argmax()]] = True


def verify_continuity(rgb, guide, proposed, max_gap=96, verified=None):
    """Keep local proofs and admit coherent weak stretches within a proposed extension."""
    if verified is None:
        verified = verify_segments(rgb,guide,proposed)
    accepted = verified.copy()
    if np.any(proposed & ~guide):
        transfer_strips(rgb,guide,proposed,accepted,max_gap)
        transfer_strips(rgb.swapaxes(0,1),guide.T,proposed.T,accepted.T,max_gap)
    return connected_growth(guide,accepted & proposed)
