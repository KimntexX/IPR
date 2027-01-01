"""Pixel-level measurement for paired-cfa-v1, before fitting the noise law."""

import numpy as np


SITE_OFFSETS = ((0, 0), (0, 1), (1, 0), (1, 1))  # (row, column) in visible CFA
TILE_SIDE = 64
MIN_TILES = 32
COORDINATES = np.arange(TILE_SIDE, dtype=np.float64) - (TILE_SIDE - 1) / 2
COORDINATE_NORM = TILE_SIDE * (COORDINATES @ COORDINATES)
TILE_DOF = TILE_SIDE ** 2 - 3


def valid_mosaic(image):
    return (isinstance(image, np.ndarray) and image.ndim == 2
            and image.dtype.kind == 'u' and image.dtype.itemsize == 2)


def valid_levels(black, white):
    return (black.shape == white.shape == (4,) and black.dtype.kind in 'iuf'
            and white.dtype.kind in 'iuf' and np.isfinite(black).all()
            and np.isfinite(white).all()
            and ((0 <= black) & (black < white) & (white <= 65535)).all())


def measure_pair(a, b, *, kind, black_a, white_a, black_b, white_b):
    """Measure a dark or flat pair in visible, unoriented U16 sensor DN.

    Black and white are absolute DN at the four visible Bayer positions,
    separately for each capture. Metadata/role matching is the caller's job.
    A valid pair keeps all four site results in row-major Bayer order, even
    on rejection. The pair's reason is the first failing site's reason.
    Warnings are diagnostic codes on each site and do not affect that verdict.
    """
    if kind not in ('dark', 'flat'):
        raise ValueError('Pair kind must be dark or flat')
    if not valid_mosaic(a) or not valid_mosaic(b) or a.shape != b.shape:
        return dict(reason='mosaic_unsupported', roi_cells_xywh=None, sites=[])

    height, width = (length // 2 for length in a.shape)
    top, left = height // 10, width // 10
    rows, columns = height - 2 * top, width - 2 * left
    if rows < 2 or columns < 2:
        return dict(reason='mosaic_unsupported', roi_cells_xywh=None, sites=[])

    try:
        black_a, white_a, black_b, white_b = map(np.asarray, (black_a, white_a, black_b, white_b))
    except (TypeError, ValueError):
        return dict(reason='metadata_missing', roi_cells_xywh=None, sites=[])
    if not valid_levels(black_a, white_a) or not valid_levels(black_b, white_b):
        return dict(reason='metadata_missing', roi_cells_xywh=None, sites=[])

    sites = []
    for site, (dy, dx) in enumerate(SITE_OFFSETS):
        region = (slice(2 * top + dy, 2 * (top + rows), 2),
                  slice(2 * left + dx, 2 * (left + columns), 2))
        plane_a = np.subtract(a[region], float(black_a[site]), dtype=np.float64)
        plane_b = np.subtract(b[region], float(black_b[site]), dtype=np.float64)
        if kind == 'dark':
            result = measure_dark_site(plane_a, plane_b)
        else:
            headrooms = (float(white_a[site]) - float(black_a[site]),
                         float(white_b[site]) - float(black_b[site]))
            result = measure_flat_site(plane_a, plane_b, headrooms)
        sites.append(result)

    return dict(reason=next((site['reason'] for site in sites if site['reason']), None),
                roi_cells_xywh=[left, top, columns, rows], sites=sites)


def measure_dark_site(a, b):
    variance = float((a - b).var(ddof=1)) / 2
    if variance <= 0:
        return dict(reason='dark_inconsistent', signal_dn=None, variance_dn2=None, warnings=[])
    return dict(reason=None, signal_dn=mean_signal(a.mean(), b.mean()), variance_dn2=variance, warnings=[])


def mean_signal(a, b):
    return float((a + b) / 2)


def excess_drift(a, b):
    return 100 * abs(a - b) > mean_signal(a, b)


def subzone_span(a, b):
    """Range of four quadrant means of the un-detrended signal."""
    h, w = a.shape
    values = [mean_signal(a[y, x].mean(), b[y, x].mean())
              for y in (slice(0, h // 2), slice(h // 2, h))
              for x in (slice(0, w // 2), slice(w // 2, w))]
    return max(values) - min(values)


def plane_residual_energy(tile):
    """Residual sum of squares against 1, x, y. Centred axes are orthogonal."""
    slope_x = (tile.sum(axis=0) @ COORDINATES) / COORDINATE_NORM
    slope_y = (tile.sum(axis=1) @ COORDINATES) / COORDINATE_NORM
    residual = tile - (tile.mean() + slope_x * COORDINATES + slope_y * COORDINATES[:, None])
    return float(np.sum(residual ** 2))


def measure_flat_site(a, b, headrooms):
    h, w = a.shape
    mean_a, mean_b = float(a.mean()), float(b.mean())
    signal = mean_signal(mean_a, mean_b)
    candidate_tiles = (h // TILE_SIDE) * (w // TILE_SIDE)
    rejected = dict(saturation=0, exposure_drift=0, nonpositive_signal=0, zero_variance=0, texture=0)
    result = dict(reason='texture_or_saturation', detail='insufficient_tiles', signal_dn=None, variance_dn2=None,
                  candidate_tiles=candidate_tiles, retained_tiles=0, tile_rejections=rejected, warnings=[])
    if min(mean_a, mean_b) <= 0:
        return {**result, 'detail': 'nonpositive_signal'}
    if 20 * subzone_span(a, b) > signal:
        result['warnings'].append('quadrant_nonuniformity')
    if excess_drift(mean_a, mean_b):
        return {**result, 'reason': 'exposure_drift', 'detail': 'mean_drift'}

    signal_tiles, temporal_tiles = [], []
    saturation_a, saturation_b = (0.95 * headroom for headroom in headrooms)
    for y in range(0, h - TILE_SIDE + 1, TILE_SIDE):
        for x in range(0, w - TILE_SIDE + 1, TILE_SIDE):
            tile = (slice(y, y + TILE_SIDE), slice(x, x + TILE_SIDE))
            ta, tb = a[tile], b[tile]
            sa, sb = float(ta.mean()), float(tb.mean())
            if ta.max() >= saturation_a or tb.max() >= saturation_b:
                rejected['saturation'] += 1
            elif min(sa, sb) <= 0:
                rejected['nonpositive_signal'] += 1
            elif excess_drift(sa, sb):
                rejected['exposure_drift'] += 1
            else:
                difference_energy = plane_residual_energy(ta - tb)
                if difference_energy <= 0:
                    rejected['zero_variance'] += 1
                elif 4 * plane_residual_energy((ta + tb) / 2) >= 2 * difference_energy:
                    rejected['texture'] += 1
                else:
                    signal_tiles.append(mean_signal(sa, sb))
                    temporal_tiles.append(difference_energy / (2 * TILE_DOF))

    result['retained_tiles'] = len(signal_tiles)
    if len(signal_tiles) >= MIN_TILES:
        result.update(reason=None, detail=None, signal_dn=float(np.median(signal_tiles)),
                      variance_dn2=float(np.median(temporal_tiles)))
    return result
