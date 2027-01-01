"""Validate connected completion strips against the new native image edge."""

import numpy as np

from guided_contour_displacement import OFFSETS, contour_tracks, crossing_features
from guided_cutout_completion import REACH, connected_growth


def verified_strips(rgb, guide, proposed, accepted):
    for track in contour_tracks(proposed):
        for segment in np.array_split(track, max(1, round(len(track)/24))):
            y, x, _ = segment.T
            direction = np.where(proposed[y, x], 1, -1)
            first = x - (direction < 0)
            # Walk inwards until the guide is reached or the proposed strip ends.
            columns = first[:, None] + direction[:, None]*np.arange(REACH+1)
            in_frame = (columns >= 0) & (columns < guide.shape[1])
            samples = columns.clip(0, guide.shape[1]-1)
            contiguous = np.logical_and.accumulate(in_frame & proposed[y[:, None],samples],axis=1)
            reaches_guide = contiguous & guide[y[:, None],samples]
            stops = reaches_guide.argmax(axis=1)
            bridge = reaches_guide.any(axis=1) & (stops > 0)
            if np.count_nonzero(bridge) < max(6, (len(y)+1)//2):
                continue
            features, sites = crossing_features(rgb, proposed, segment)
            center = len(OFFSETS)//2
            short, wide, within = features[:,center,:3].T
            local_peak = np.where(sites & (np.abs(OFFSETS) <= 6), features[:,:,0], 0).max(axis=1)
            edge = (short >= .024) & (short >= .68*local_peak)
            edge &= (wide >= .028) & (short >= .75*within)
            passing = bridge & edge
            if np.count_nonzero(passing) < .60*np.count_nonzero(bridge):
                continue
            # A short weak edge may be supported by the rest of its segment.
            for i in np.flatnonzero(bridge):
                accepted[y[i],samples[i,:stops[i]]] = True


def verify_segments(rgb, guide, proposed):
    if rgb.shape[:2] != guide.shape or guide.shape != proposed.shape:
        raise ValueError("Guide, completion and RGB geometry must match")
    accepted = np.zeros_like(guide)
    if np.any(proposed & ~guide):
        verified_strips(rgb,guide,proposed,accepted)
        verified_strips(rgb.swapaxes(0,1),guide.T,proposed.T,accepted.T)
    return connected_growth(guide, accepted & proposed)
