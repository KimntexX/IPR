"""Compare linear, registered still-image renders on fixed reference ROIs."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path

import numpy as np


REC2020_LUMA = np.array([0.2627, 0.6780, 0.0593])


def luminance(image):
    return image if image.ndim == 2 else image @ REC2020_LUMA


def select(image, rect, scale, coverage=None):
    x, y, w, h = rect
    if (any(type(n) is not int for n in rect) or min(x, y) < 0 or min(w, h) <= 0
            or (x + w) * scale > image.shape[1] or (y + h) * scale > image.shape[0]):
        raise ValueError(f'ROI {rect} is outside the common reference grid')
    region = (slice(y * scale, (y + h) * scale), slice(x * scale, (x + w) * scale))
    values = np.asarray(image[region], dtype=np.float64)
    if coverage is not None and not np.all(np.isfinite(coverage[region]) & (coverage[region] > 0)):
        raise ValueError(f'ROI {rect} contains uncovered samples')
    if not np.isfinite(values).all():
        raise ValueError(f'ROI {rect} contains non-finite samples')
    return values


def rising_crossing(xs, ys, level, *, near=None):
    indices = np.flatnonzero((ys[:-1] < level) & (ys[1:] >= level))
    if not indices.size:
        raise ValueError(f'No rising crossing at {level}')
    i = int(indices[0] if near is None else indices[np.argmin(abs(xs[indices] - near))])
    return float(xs[i] + (xs[i + 1] - xs[i]) * (level - ys[i]) / (ys[i + 1] - ys[i]))


def edge_metrics(image, rect, line, scale, coverage=None):
    """Slanted edge, fixed line and integration band, in native-pixel units."""
    data = select(image, rect, scale, coverage)
    x0, y0, nx, ny = map(float, line)
    norm = np.hypot(nx, ny)
    if not np.isfinite(line).all() or norm == 0:
        raise ValueError('A finite edge point and nonzero normal are required')
    y, x = np.indices(data.shape[:2], dtype=np.float64)
    distance = (((x + .5) / scale + rect[0] - x0) * nx
                + ((y + .5) / scale + rect[1] - y0) * ny) / norm

    step, half = .25, 6.
    n = int(2 * half / step)
    support = (distance >= -half) & (distance < half)
    index = np.floor((distance[support] + half) / step).astype(int).clip(0, n - 1)
    count = np.bincount(index, minlength=n)
    if np.min(count) < 4:
        raise ValueError('Slanted edge needs at least four samples per ESF bin')
    axis = (np.arange(n) + .5) * step - half

    def normalized_esf(plane):
        esf = np.bincount(index, weights=plane[support], minlength=n) / count
        low, high = float(esf[:8].mean()), float(esf[-8:].mean())
        if high == low:
            raise ValueError('Edge has no contrast')
        return (esf - low) / (high - low)

    esf = normalized_esf(luminance(data))
    centre = rising_crossing(axis, esf, .5, near=0.)
    lsf = np.diff(esf) * np.hanning(esf.size - 1)
    frequency = np.fft.rfftfreq(2048, d=step)
    spectrum = np.abs(np.fft.rfft(lsf, n=2048))
    if spectrum[0] <= np.finfo(float).eps:
        raise ValueError('Unusable line spread')
    # Correct the response of the finite difference and keep the output Nyquist limit.
    valid = frequency <= scale / 2
    f = frequency[valid]
    mtf = spectrum[valid] / spectrum[0] / np.sinc(f * step)
    o = dict(mtf50_cycles_per_native_pixel=None,
             overshoot=float(max(0, np.max(esf) - 1)),
             undershoot=float(max(0, -np.min(esf))),
             edge_center_native_px=centre, samples_per_bin_min=int(np.min(count)))
    if np.any(mtf <= .5):
        o['mtf50_cycles_per_native_pixel'] = rising_crossing(f, -mtf, -.5)
    if data.ndim == 3:
        crossings = [rising_crossing(axis, normalized_esf(data[..., i]), .5, near=centre)
                     for i in range(3)]
        o['fringe_rb_vs_g_native_px'] = [crossings[0] - crossings[1], crossings[2] - crossings[1]]
    return o


def star_metrics(image, rect, scale, coverage=None, saturation=None):
    """Elliptical Gaussian FWHM from a quadratic fit of the log stellar core."""
    data = select(image, rect, scale, coverage)
    plane = luminance(data)
    if min(plane.shape) < 5:
        raise ValueError('Star ROI is too small')
    if saturation is not None and np.max(data) >= saturation:
        raise ValueError('Saturated star')
    border = np.r_[plane[0], plane[-1], plane[1:-1, 0], plane[1:-1, -1]]
    background = float(np.median(border))
    signal = plane - background
    peak = float(np.max(signal))
    if peak <= 0:
        raise ValueError('Star has no positive peak')
    y, x = np.indices(plane.shape, dtype=np.float64)
    selected = signal >= .2 * peak
    x = (x[selected] + .5 - plane.shape[1] / 2) / scale
    y = (y[selected] + .5 - plane.shape[0] / 2) / scale
    design = np.column_stack((x*x, x*y, y*y, x, y, np.ones_like(x)))
    quadratic, _, rank, _ = np.linalg.lstsq(design, np.log(signal[selected]), rcond=None)
    a, b, c, dx, dy, _ = quadratic
    precision = -np.array([[2*a, b], [b, 2*c]])
    eigenvalues = np.linalg.eigvalsh(precision)
    if rank != 6 or eigenvalues[0] <= 0:
        raise ValueError('Unusable stellar profile')
    offset = np.linalg.solve(precision, [-dx, -dy])
    if np.any(abs(offset) >= np.array(plane.shape[::-1]) / (2 * scale)):
        raise ValueError('Fitted star centre is outside its ROI')
    widths = 2 * np.sqrt(2 * np.log(2) / eigenvalues)
    return dict(fwhm_major_native_px=float(widths[0]), fwhm_minor_native_px=float(widths[1]),
                axis_ratio=float(widths[1] / widths[0]), background=background)


def flat_statistics(data, scale):
    p = 2 * scale
    if min(data.shape[:2]) < p:
        raise ValueError('Flat ROI is too small for CFA phases')
    y, x = np.indices(data.shape[:2], dtype=np.float64)
    design = np.column_stack((np.ones(x.size), x.ravel(), y.ravel()))
    planes = luminance(data)[..., None]
    if data.ndim == 3:
        planes = np.concatenate((planes, data), axis=2)
    values = planes.reshape(x.size, -1)
    trend, *_ = np.linalg.lstsq(design, values, rcond=None)
    residual = (values - design @ trend).reshape(planes.shape)
    phase = np.array([residual[dy::p, dx::p].mean(axis=(0, 1)) for dy in range(p) for dx in range(p)])
    rms = np.sqrt(np.sum(residual**2, axis=(0, 1)) / (x.size - 3))
    result = dict(mean=float(values[:, 0].mean()), noise_std=float(rms[0]),
                  phase_period_output_px=p, phase_offsets=phase[:, 0].tolist(),
                  grid_peak_to_peak=float(np.ptp(phase[:, 0])))
    if data.ndim == 3:
        result['rgb_noise_std'] = rms[1:].tolist()
        result['rgb_grid_peak_to_peak'] = np.ptp(phase[:, 1:], axis=0).tolist()
    return result


def flat_metrics(image, rect, scale, coverage=None):
    data = select(image, rect, scale, coverage)
    result = flat_statistics(data, scale)
    if scale == 2:
        height, width = data.shape[:2]
        reduced = data.reshape(height // 2, 2, width // 2, 2, *data.shape[2:]).mean(axis=(1, 3))
        result['area_reduced_to_native_grid'] = flat_statistics(reduced, 1)
    return result


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def measure(record, directory, regions):
    path = directory / record['linear_npy']
    scale = record['scale']
    image = np.load(path, mmap_mode='r', allow_pickle=False)
    if (type(scale) is not int or scale not in (1, 2) or image.dtype.kind not in 'iuf'
            or not (image.ndim == 2 or (image.ndim == 3 and image.shape[2] == 3))
            or any(n == 0 or n % scale for n in image.shape[:2])):
        raise ValueError('Expected grey or Rec.2020 RGB array on an integer x1/x2 grid')
    weights = None
    if 'weight_npy' in record:
        weights = np.load(directory / record['weight_npy'], mmap_mode='r', allow_pickle=False)
        if weights.shape != image.shape:
            raise ValueError('Coverage must match the image')
    return dict(input_sha256=sha256(path), output_scale=scale,
                reference_hw=[n // scale for n in image.shape[:2]],
                coverage_sha256=sha256(directory / record['weight_npy']) if weights is not None else None,
                edges=[edge_metrics(image, r['rect'], r['line'], scale, weights) for r in regions.get('edges', [])],
                stars=[star_metrics(image, r['rect'], scale, weights, r.get('saturation'))
                       for r in regions.get('stars', [])],
                flats=[flat_metrics(image, r['rect'], scale, weights) for r in regions.get('flats', [])])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    spec = json.loads(args.manifest.read_text(encoding='utf-8'))
    regions = spec['regions']
    if not (regions.get('edges') or regions.get('stars')) or not regions.get('flats'):
        parser.error('Supply at least one edge or star and one flat ROI')
    roles = ('best_single', 'current_stack', 'candidate')
    results = {role: measure(spec[role], args.manifest.parent, regions)
               for role in roles if role in spec}
    if not all(role in results for role in roles[:2]) or len({tuple(r['reference_hw']) for r in results.values()}) != 1:
        parser.error('Best single and current stack on the same registered reference are required')
    proof = dict(schema_version=1, data_version=1, campaign_id=args.output.stem,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(), analyzer_sha256=sha256(Path(__file__)),
                 manifest_sha256=sha256(args.manifest), source_revision=spec['source_revision'],
                 numpy_version=np.__version__, acquisition=spec.get('acquisition'),
                 regions=regions, results=results)
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(proof, stream, indent=2, allow_nan=False)
        stream.write('\n')


if __name__ == '__main__':
    main()
