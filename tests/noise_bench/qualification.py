"""Reference for the per-position paired-CFA qualification contract."""

from math import fsum, isfinite, sqrt
from statistics import median


def qualify_plane(white, black, dark_fit, dark_reserved, flat_fit, flat_reserved, *, minimum_flat_fit=6):
    """Fit b from dark pairs, fit a from flat levels, and evaluate reserved data.

    A flat is (signal DN after black, temporal variance DN², accepted tiles).
    Each item represents a distinct exposure level after pixel-level screening.
    The input is also the contract for the future C++ port of this calculation.
    The study may vary the minimum fitted levels while retaining the holdout.
    """
    if len(dark_fit) < 3 or not dark_reserved:
        return {'reason': 'dark_count'}
    if minimum_flat_fit < 2:
        raise ValueError('The fit requires at least two distinct exposure levels')
    if len(flat_fit) < minimum_flat_fit or not flat_reserved:
        return {'reason': 'level_count'}
    if not (isfinite(white) and isfinite(black) and 0 <= black < white <= 65535):
        return {'reason': 'metadata_missing'}
    if any(not isfinite(v) or v <= 0 for v in (*dark_fit, *dark_reserved)):
        return {'reason': 'dark_inconsistent'}

    headroom = white - black
    for signal, variance, tiles in (*flat_fit, *flat_reserved):
        if not (isfinite(signal) and 0 < signal < .95 * headroom
                and isfinite(variance) and 0 < variance <= 65535 ** 2 and tiles >= 32):
            return {'reason': 'texture_or_saturation'}
    signals = [signal for signal, _, _ in flat_fit]
    if len(set(signals)) != len(signals):
        return {'reason': 'level_count'}
    low, high = min(signals), max(signals)
    if high - low < .20 * headroom or any(not low <= s <= high for s, _, _ in flat_reserved):
        return {'reason': 'insufficient_signal_span'}

    read = median(dark_fit)
    if max(abs(read / v - 1) for v in dark_fit) > .25:
        return {'reason': 'dark_inconsistent'}
    # Relative least squares with a fixed intercept. Rescale before taking
    # the weighted products to keep the fit independent of the variance units.
    scale = min(variance for _, variance, _ in flat_fit)
    weights = [(scale / var) ** 2 for _, var, _ in flat_fit]
    numerator = fsum(w * s * (v - read) for w, (s, v, _) in zip(weights, flat_fit))
    denominator = fsum(w * s * s for w, (s, _, _) in zip(weights, flat_fit))
    if denominator <= 0:
        return {'reason': 'invalid_fit'}
    slope = numerator / denominator
    if not (0 < slope <= 1024 and read <= 65535 ** 2):
        return {'reason': 'invalid_fit'}
    rms = sqrt(fsum(((slope * s + read) / v - 1) ** 2 for s, v, _ in flat_fit) / len(flat_fit))
    if rms > .20:
        return {'reason': 'invalid_fit'}
    holdout = median(abs((slope * s + read) / v - 1) for s, v, _ in flat_reserved)
    dark_holdout = median(abs(read / v - 1) for v in dark_reserved)
    if holdout > .25 or dark_holdout > .25:
        return {'reason': 'reserved_error'}
    return dict(black_dn=black, shot_slope_dn=slope, read_variance_dn2=read,
                signal_min_dn=low, signal_max_dn=high, fit_rms_relative=rms,
                reserved_abs_relative_median=holdout, reserved_dark_abs_relative=dark_holdout)


def normalized_law(shot_slope_dn, read_variance_dn2, divisor_dn):
    """Variance in a pixel divided by divisor², before white balance."""
    if not (isfinite(divisor_dn) and divisor_dn > 0):
        raise ValueError('Positive finite RAW divisor required')
    return shot_slope_dn / divisor_dn, read_variance_dn2 / (divisor_dn * divisor_dn)
