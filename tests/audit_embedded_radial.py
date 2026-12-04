"""Screen CTMD radial maps at 24 mm and score one frozen map at 105 mm."""

import argparse
from datetime import datetime, timezone
import itertools
import json
from pathlib import Path

import cv2 as cv
import numpy as np

from audit_embedded_lens_profile import BANDS, load_preview, matched_points, sha256


CALIBRATION = '6V1A0032'
VALIDATION = '6V1A9539'
MAX_P95_PX = 3.0
HYPOTHESES = tuple(itertools.product(
    (1, 2, 3), ('native_pixels', 'diagonal_4096', 'diagonal_last_knot'),
    ('factor', 'reciprocal', 'integral', 'integral_reciprocal'),
    ('output_to_source', 'source_to_output'),
    ('unit', 'fill_no_shrink', 'fill_maximum_area'),
))


def interpolate(x, knots, values):
    return np.interp(x, knots, values, left=np.nan, right=np.nan)


def radial_map(parameters, shot, half_size):
    curve_index, coordinate, interpretation, direction, scaling = parameters
    positions = np.asarray(shot['positions_raw'], dtype=float)
    diagonal = np.linalg.norm(half_size)
    if coordinate == 'diagonal_4096':
        positions *= diagonal / 4096
    if coordinate == 'diagonal_last_knot':
        positions *= diagonal / positions[-1]
    curve = np.asarray(shot['unknown_curves_q14_raw'][curve_index - 1]) / 16384
    if interpretation in ('reciprocal', 'integral_reciprocal'):
        curve = 1 / curve
    grid = np.unique(np.concatenate((positions, np.linspace(0, positions[-1], 8193))))
    factor = np.interp(grid, positions, curve)
    if interpretation.startswith('integral'):
        mapped = np.concatenate(([0.], np.cumsum(np.diff(grid) * (factor[1:] + factor[:-1]) / 2)))
    else:
        mapped = grid * factor
    if direction == 'source_to_output':
        grid, mapped = mapped, grid
    if not (np.all(np.diff(grid) > 0) and np.all(np.diff(mapped) > 0)):
        return None, None
    if scaling == 'unit':
        return (grid, mapped), 1.

    # Rectangle edges contain every radius from the closest side to the corner.
    # Invert the map to find the largest input scale with no missing source pixels.
    boundary = np.linspace(min(half_size), diagonal, 4097)
    limit = np.interp(boundary, mapped, grid, right=grid[-1]) / boundary
    scale = float(limit.min())
    if scaling == 'fill_no_shrink':
        scale = min(1., scale)
    return (grid, mapped), scale


def measure_inputs(base, stem, prior):
    pair = prior['pixel_pairs'][stem]
    off_path = base / 'neutre' / pair['tiff_off']['name']
    on_path = base / 'objectif' / pair['tiff_on']['name']
    for path, state in ((off_path, 'tiff_off'), (on_path, 'tiff_on')):
        if sha256(path) != pair[state]['sha256']:
            raise ValueError(f'Export differs from the controlled pair: {path}')
    off, dimensions, _ = load_preview(off_path)
    on, corrected_dimensions, xmp = load_preview(on_path)
    if dimensions != corrected_dimensions:
        raise ValueError(f'Mismatched canvas: {stem}')
    shot = prior['raw_and_sidecars'][stem]
    _, _, radius, ratio, half_size, matches = matched_points(off, on, dimensions, shot['focal_mm'])
    geometry = xmp['geometry']
    normalized_radius = radius / (shot['focal_mm'] * max(dimensions) / 36)
    xmp_ratio = float(geometry['ScaleFactor']) * (
        1 + sum(float(geometry[f'RadialDistortParam{i}']) * normalized_radius ** (2*i)
                for i in (1, 2, 3)))
    return shot, half_size, radius, radius * ratio, radius * xmp_ratio, matches


def residual_metrics(residual):
    return dict(median_signed_px=float(np.median(residual)),
                p95_absolute_px=float(np.quantile(np.abs(residual), .95)),
                rmse_px=float(np.sqrt(np.mean(residual ** 2))))


def evaluate(radial, source, radius, diagonal):
    if not np.all(np.isfinite(radial)):
        return dict(status='outside_measured_knot_domain',
                    covered_points=int(np.isfinite(radial).sum()))
    residual = radial - source
    bands = []
    for lo, hi in BANDS:
        mask = (radius >= lo * diagonal) & (radius < hi * diagonal)
        if mask.any():
            bands.append(dict(fraction_of_diagonal=[lo, hi], inliers=int(mask.sum()),
                              **residual_metrics(residual[mask])))
    return dict(status='measured', bands=bands, **residual_metrics(residual))


def score(parameters, shot, half_size, radius, source):
    mapping, scale = radial_map(parameters, shot, half_size)
    if mapping is None:
        return dict(status='non_monotonic')
    return dict(output_radius_scale=scale,
                **evaluate(interpolate(radius * scale, *mapping),
                           source, radius, np.linalg.norm(half_size)))


def audit(base, prior):
    shot, half_size, radius, source, oracle, matches = measure_inputs(base, CALIBRATION, prior)
    rows = []
    for parameters in HYPOTHESES:
        result = score(parameters, shot, half_size, radius, source)
        result.pop('bands', None)
        rows.append(dict(hypothesis=list(parameters), **result))
    winner = min((row for row in rows if row['status'] == 'measured'),
                 key=lambda row: row['p95_absolute_px'])
    selected = dict(hypothesis=winner['hypothesis'],
                    **score(winner['hypothesis'], shot, half_size, radius, source))
    calibration = dict(photo=CALIBRATION, focal_mm=shot['focal_mm'], raw_matches=matches,
                       retained_matches=len(radius), hypotheses=rows,
                       xmp=evaluate(oracle, source, radius, np.linalg.norm(half_size)))
    print(f"Frozen on {CALIBRATION}: {winner['hypothesis']} ({winner['p95_absolute_px']:.3f} px)",
          flush=True)

    shot, half_size, radius, source, oracle, matches = measure_inputs(base, VALIDATION, prior)
    held_out = score(winner['hypothesis'], shot, half_size, radius, source)
    validation = dict(photo=VALIDATION, focal_mm=shot['focal_mm'], raw_matches=matches,
                      retained_matches=len(radius), frozen_hypothesis=held_out,
                      xmp=evaluate(oracle, source, radius, np.linalg.norm(half_size)))
    derived = all(row.get('p95_absolute_px', np.inf) <= MAX_P95_PX for row in (winner, held_out))
    return dict(calibration=calibration, selected=selected, validation=validation,
                acceptance_p95_px=MAX_P95_PX, geometry_derived=derived)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('prior_proof', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Output already exists')
    cv.setNumThreads(3)
    prior = json.loads(args.prior_proof.read_text(encoding='utf-8'))
    proof = dict(campaign_id=args.output.stem, schema_version=1, data_version=1, issue=45,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(),
                 protocol='Frozen radial hypothesis at 24 mm, tested once at 105 mm',
                 reference_revision='ecc3b51',
                 input_proof=args.prior_proof.name, input_proof_sha256=sha256(args.prior_proof),
                 script_sha256=sha256(Path(__file__)), opencv_version=cv.__version__,
                 matcher_sha256=sha256(Path(__file__).with_name('audit_embedded_lens_profile.py')),
                 numpy_version=np.__version__, **audit(args.base, prior))
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(proof, stream, indent=2, allow_nan=False)
        stream.write('\n')


if __name__ == '__main__':
    main()
