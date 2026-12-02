"""Numerical reference for registered, weighted CFA drop accumulation."""

import numpy as np


PATTERNS = ('RGGB', 'BGGR', 'GRBG', 'GBRG')


def bayer_drizzle(frames, transforms, pattern, reference_hw, *, scale=2, pixfrac=0.8,
                  frame_weights=None, valid_masks=None):
    """Return (linear RGB, RGB weights) on the reference grid, in float64.

    Frame-to-reference homographies act on centres (x+.5, y+.5) in pixel
    boundary coordinates. Square drops are axis-aligned on the reference
    canvas. A zero-weight channel contains zero and means no observation.
    """
    frames, transforms = tuple(map(np.asarray, frames)), tuple(map(np.asarray, transforms))
    count = len(frames)
    if not count or len(transforms) != count or pattern not in PATTERNS:
        raise ValueError('One transform per frame and an explicit Bayer pattern required')
    if (type(scale) is not int or scale not in (1, 2) or not np.isfinite(pixfrac)
            or not 0 < pixfrac <= 1 or len(reference_hw) != 2
            or any(type(n) is not int or n <= 0 for n in reference_hw)):
        raise ValueError('Invalid reference dimensions, scale or drop size')
    if any(f.ndim != 2 or not f.size or f.shape != frames[0].shape
           or f.dtype.kind not in 'iuf' or not np.isfinite(f).all() for f in frames):
        raise ValueError('Expected equally sized finite linear CFA mosaics')
    if any(h.shape != (3, 3) or h.dtype.kind not in 'iuf' or not np.isfinite(h).all()
           for h in transforms):
        raise ValueError('Expected finite 3 x 3 homographies')

    quality = np.ones(count) if frame_weights is None else np.asarray(frame_weights, dtype=np.float64)
    masks = (None,) * count if valid_masks is None else tuple(valid_masks)
    if (quality.shape != (count,) or not np.isfinite(quality).all() or (quality < 0).any()
            or len(masks) != count or any(m is not None and
                                        (m.shape != frames[0].shape or m.dtype != np.bool_) for m in masks)):
        raise ValueError('Invalid frame weights or boolean sample masks')

    height, width = (scale * length for length in reference_hw)
    total = np.zeros((height, width, 3), dtype=np.float64)
    weights = np.zeros_like(total)
    colours = np.array(['RGB'.index(c) for c in pattern]).reshape(2, 2)
    side = scale * float(pixfrac)
    if side * side == 0:
        raise ValueError('Drop area must be representable')
    for frame, transform, weight, mask in zip(frames, transforms, quality, masks, strict=True):
        if weight:
            accumulate(frame, transform.astype(np.float64), weight, mask, colours, scale, side, total, weights)
    if not np.isfinite(total).all() or not np.isfinite(weights).all():
        raise ValueError('Accumulation exceeds float64 range')
    np.divide(total, weights, out=total, where=weights > 0)
    return total, weights


def accumulate(frame, transform, quality, mask, colours, scale, side, total, weights):
    height, width = total.shape[:2]
    radius = side / 2
    x_index = np.arange(frame.shape[1])[None, :]
    x = x_index + 0.5
    for row in range(0, frame.shape[0], 64):
        end = min(row + 64, frame.shape[0])
        y_index = np.arange(row, end)[:, None]
        y = y_index + 0.5
        h = transform
        denominator = h[2, 0] * x + h[2, 1] * y + h[2, 2]
        with np.errstate(divide='ignore', invalid='ignore', over='ignore'):
            cx = scale * (h[0, 0] * x + h[0, 1] * y + h[0, 2]) / denominator
            cy = scale * (h[1, 0] * x + h[1, 1] * y + h[1, 2]) / denominator
        keep = (cx > -radius) & (cx < width + radius) & (cy > -radius) & (cy < height + radius)
        if mask is not None:
            keep &= mask[row:end]
        cx, cy = cx[keep], cy[keep]
        values = frame[row:end][keep]
        channel = colours[y_index % 2, x_index % 2][keep]
        left, top = np.floor(cx - radius).astype(np.int64), np.floor(cy - radius).astype(np.int64)
        # A drop of side <= 2 can touch at most three output cells per axis.
        for dy in range(3):
            iy = top + dy
            overlap_y = np.minimum(iy + 1, cy + radius) - np.maximum(iy, cy - radius)
            for dx in range(3):
                ix = left + dx
                overlap_x = np.minimum(ix + 1, cx + radius) - np.maximum(ix, cx - radius)
                inside = ((ix >= 0) & (ix < width) & (iy >= 0) & (iy < height)
                          & (overlap_x > 0) & (overlap_y > 0))
                area = (overlap_x[inside] / side) * (overlap_y[inside] / side)
                index = iy[inside], ix[inside], channel[inside]
                weight = area * quality
                np.add.at(total, index, weight * values[inside])
                np.add.at(weights, index, weight)
