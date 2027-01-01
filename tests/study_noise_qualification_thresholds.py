"""Screen the same paired CFA measurements under predeclared qualification policies."""

import argparse
from collections import Counter
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from noise_bench import paired_cfa as cfa
from noise_bench.qualification import qualify_plane
from noise_bench.session import plan_session


# Quadrant limit, global and per-tile drift limit, fitted levels. The last policy
# is a diagnostic interaction. Every other variant changes exactly one axis.
POLICIES = {
    'baseline': (.05, .01, 6),
    'quadrants_10pct': (.10, .01, 6),
    'quadrants_20pct': (.20, .01, 6),
    'quadrants_off': (None, .01, 6),
    'drift_2pct': (.05, .02, 6),
    'drift_3pct': (.05, .03, 6),
    'drift_5pct': (.05, .05, 6),
    'levels_5_plus_1': (.05, .01, 5),
    'levels_4_plus_1': (.05, .01, 4),
    'diagnostic_combined': (None, .03, 4),
}
SCREENS = tuple(dict.fromkeys((quadrants, drift) for quadrants, drift, _ in POLICIES.values()))


def digest(path):
    with path.open('rb') as file:
        return hashlib.file_digest(file, 'sha256').hexdigest()


def flat_tiles(a, b, headrooms):
    """Vectorized sufficient statistics. Pass/fail rules are applied later."""
    side, tiles = cfa.TILE_SIDE, []
    cols = b.shape[1] // side
    if not cols:
        return np.empty((0, 6))
    for y in range(0, b.shape[0] - side + 1, side):
        x = a[y:y + side, :cols * side].reshape(side, cols, side).transpose(1, 0, 2)
        z = b[y:y + side, :cols * side].reshape(side, cols, side).transpose(1, 0, 2)
        mean_a, mean_b = x.mean(axis=(1, 2)), z.mean(axis=(1, 2))
        mean_signal = (mean_a + mean_b) / 2
        saturation = (x.max(axis=(1, 2)) >= .95 * headrooms[0]) | (z.max(axis=(1, 2)) >= .95 * headrooms[1])
        variance_difference = residual_energy(x - z)
        variance_mean = residual_energy((x + z) / 2)
        tiles.append(np.column_stack((mean_signal, abs(mean_a - mean_b), (mean_a <= 0) | (mean_b <= 0),
                                      saturation, variance_difference, variance_mean)))
    return np.concatenate(tiles) if tiles else np.empty((0, 6))


def residual_energy(tiles):
    axis = cfa.COORDINATES
    p = (tiles.sum(axis=1) * axis).sum(axis=1) / cfa.COORDINATE_NORM
    q = (tiles.sum(axis=2) * axis).sum(axis=1) / cfa.COORDINATE_NORM
    residual = tiles - (tiles.mean(axis=(1, 2))[:, None, None] + p[:, None, None] * axis
                        + q[:, None, None] * axis[:, None])
    return (residual ** 2).sum(axis=(1, 2))


def tile_gate(tiles, quadrants, drift, global_a, global_b, quadrant_span):
    signal = (global_a + global_b) / 2
    drift_percent = 100 * drift
    if min(global_a, global_b) <= 0:
        return dict(detail='nonpositive_signal', retained=0)
    if 100 * abs(global_a - global_b) > drift_percent * signal:
        return dict(detail='mean_drift', retained=0)
    if quadrants is not None and 100 * quadrant_span > (quadrants * 100) * signal:
        return dict(detail='quadrant_nonuniformity', retained=0)
    s, delta, nonpositive, saturated, ed, em = tiles.T
    accepted = ((saturated == 0) & (nonpositive == 0) & (100 * delta <= drift_percent * s)
                & (ed > 0) & (4 * em < 2 * ed))
    count = int(accepted.sum())
    if count < cfa.MIN_TILES:
        return dict(detail='insufficient_tiles', retained=count)
    s, var = s[accepted], ed[accepted] / (2 * cfa.TILE_DOF)
    p25, p45, med, p55, p75 = np.quantile(s, (.25, .45, .5, .55, .75))
    med_var = float(np.median(var))
    near = var[(s >= p45) & (s <= p55)]
    return dict(detail=None, retained=count, signal_dn=float(med), variance_dn2=med_var,
                signal_iqr_fraction=float((p75 - p25) / med),
                variance_near_median_signal_ratio=float(np.median(near) / med_var) if near.size else None)


def pair_stats(pair, records, executable, scratch, *, dark):
    sources = [records[name] for name in pair]
    with tempfile.TemporaryDirectory(dir=scratch) as temporary:
        frames = []
        for i, record in enumerate(sources):
            output = Path(temporary) / f'{i}.u16'
            subprocess.run([executable, 'mosaic', record['path'], output], check=True, timeout=60)
            dims = record['dimensions_hw']
            if output.stat().st_size != dims[0] * dims[1] * 2:
                raise ValueError(f'Unexpected mosaic size for {record["name"]}')
            # Read into bounded arrays so temporary files are closed before cleanup on Windows.
            frames.append(np.fromfile(output, dtype='<u2').reshape(dims))
    if dark:
        result = cfa.measure_pair(*frames, kind='dark',
                                  black_a=sources[0]['black_dn'], white_a=sources[0]['white_dn'],
                                  black_b=sources[1]['black_dn'], white_b=sources[1]['white_dn'])
        return [r.get('variance_dn2') for r in result['sites']]
    height, width = (length // 2 for length in frames[0].shape)
    top, left = height // 10, width // 10
    result = []
    for k, (dy, dx) in enumerate(cfa.SITE_OFFSETS):
        region = (slice(2 * top + dy, 2 * (height - top), 2),
                  slice(2 * left + dx, 2 * (width - left), 2))
        blacks = [record['black_dn'][k] for record in sources]
        a, b = [np.subtract(frame[region], black, dtype=np.float64) for frame, black in zip(frames, blacks)]
        headrooms = [record['white_dn'][k] - black for record, black in zip(sources, blacks)]
        ga, gb, span = float(a.mean()), float(b.mean()), cfa.subzone_span(a, b)
        global_signal = (ga + gb) / 2
        tiles = flat_tiles(a, b, headrooms)
        result.append(dict(
            window_drift=abs(ga - gb) / global_signal if global_signal > 0 else None,
            quadrant_fraction=span / global_signal if global_signal > 0 else None,
            screens=[tile_gate(tiles, q, d, ga, gb, span) for q, d in SCREENS]))
    return result


def extract_measurements(plan, records, executable, scratch, destination):
    measurements = {}
    seen = set()
    for row in plan['isos']:
        dark_pairs = [entry['names'] for kind in ('dark_fit', 'dark_reserved') for entry in row[kind]]
        flat_pairs = [pair for kind in ('flat_fit', 'flat_reserved') for level in row[kind] for pair in level['pairs']]
        for dark, pairs in ((True, dark_pairs), (False, flat_pairs)):
            for pair in pairs:
                key = '|'.join(pair)
                if key in seen:
                    raise ValueError('A physical pair appears twice in the fixed plan')
                seen.add(key)
                measurements[key] = pair_stats(pair, records, executable, scratch, dark=dark)
        print(f'ISO {row["iso"]}: {len(dark_pairs)} dark pairs and {len(flat_pairs)} flat pairs', flush=True)
    with destination.open('x', encoding='utf-8') as stream:
        json.dump(measurements, stream, allow_nan=False)
    return measurements


def isolated_level(level, measurements, screen, site):
    pairs = [measurements['|'.join(pair)][site]['screens'][screen] for pair in level['pairs']]
    if any(row['detail'] is not None for row in pairs):
        return None
    return (float(np.median([row['signal_dn'] for row in pairs])),
            float(np.median([row['variance_dn2'] for row in pairs])),
            min(row['retained'] for row in pairs))


def catalogue_comparison(result, reference, reserved, darks):
    if reference is None:
        return None
    a, b = reference['shot_slope_dn'], reference['read_variance_dn2']
    if 'shot_slope_dn' in result:
        result['relative_to_catalogue'] = dict(
            slope=result['shot_slope_dn'] / a - 1 if a else None,
            read_variance=result['read_variance_dn2'] / b - 1 if b else None)
    return dict(reserved_dark_errors=[abs(b / v - 1) for v in darks if b is not None and v],
                reserved_flat_errors=[abs((a * row[0] + b) / row[1] - 1)
                                      for row in reserved if row is not None and a is not None and b is not None])


def summarize_iso(iso, measurements, records, reference):
    identifiers = [name for kind in ('dark_fit', 'dark_reserved') for pair in iso[kind] for name in pair['names']]
    identifiers.extend(name for kind in ('flat_fit', 'flat_reserved') for level in iso[kind]
                       for pair in level['pairs'] for name in pair)
    plane_results = []
    for site in range(4):
        darks = [[measurements['|'.join(pair['names'])][site] or 0. for pair in iso[kind]]
                 for kind in ('dark_fit', 'dark_reserved')]
        black = float(np.mean([records[name]['black_dn'][site] for name in identifiers])) if identifiers else None
        white = records[identifiers[0]]['white_dn'][site] if identifiers else None
        shared_screen = SCREENS.index((None, .03))
        shared_reserved = [isolated_level(level, measurements, shared_screen, site)
                           for level in iso['flat_reserved']]
        median = float(np.median(darks[0])) if darks[0] else None
        plane = {}
        for name, policy in POLICIES.items():
            quadrants, drift, minimum = policy
            i = SCREENS.index((quadrants, drift))
            fit, reserved = [[isolated_level(level, measurements, i, site) for level in iso[kind]]
                             for kind in ('flat_fit', 'flat_reserved')]
            fitted = [level for level in fit if level is not None]
            verified = [level if level is not None else (0., 0., 0) for level in reserved]
            if not identifiers:
                outcome = dict(reason='dark_count')
            else:
                outcome = qualify_plane(white, black, *darks, fitted, verified, minimum_flat_fit=minimum)
            outcome.update(valid_fit_levels=len(fitted), valid_reserved_levels=sum(row is not None for row in reserved),
                           fit_levels=fit, reserved_levels=reserved)
            outcome['catalogue_holdout'] = catalogue_comparison(outcome, reference[site], reserved, darks[1])
            if 'reason' not in outcome:
                # Common support is for comparing predictions only, never for a qualification verdict.
                a, b = outcome['shot_slope_dn'], outcome['read_variance_dn2']
                outcome['shared_reserved_flat_errors'] = [abs((a * row[0] + b) / row[1] - 1)
                                                          for row in shared_reserved if row is not None]
            plane[name] = outcome
        ref = reference[site]
        plane_results.append(dict(black_dn=black, white_dn=white, dark_fit=darks[0], dark_reserved=darks[1],
                                  median_dark_fit=median,
                                  dark_holdout_errors=[abs(median / v - 1) for v in darks[1] if v and median is not None],
                                  shared_reserved_levels=shared_reserved,
                                  catalogue_shared_holdout=catalogue_comparison({}, ref, shared_reserved, darks[1]),
                                  catalogue=ref, candidates=plane))
    statuses = {name: sorted({site['candidates'][name]['reason'] for site in plane_results
                             if 'reason' in site['candidates'][name]}) for name in POLICIES}
    return dict(plan=iso, sites=plane_results, refusal_by_policy=statuses)


def run(sources, executable, catalogue, scratch):
    captures = json.loads(sources.read_text(encoding='utf-8'))
    records = {row['name']: row for row in captures}
    if len(records) != len(captures):
        raise ValueError('Source basenames must be unique within the session')
    plan = plan_session(captures)
    if plan['reason'] or not plan['isos']:
        raise ValueError(f'Cannot plan {sources.name}: {plan["reason"]}')
    first = next(row for row in captures if 'model' in row)
    model = first['model'].removeprefix(first['make'] + ' ')
    ref = next(c for c in catalogue['cameras'] if c['model'] == model)
    reference = {row['iso']: row['positions'] for row in ref['isos']}
    path = scratch / f'{sources.stem}-pairs.json'
    measurements = extract_measurements(plan, records, executable, scratch, path)
    rows = [summarize_iso(iso, measurements, records, reference.get(iso['iso'], [None] * 4))
            for iso in plan['isos']]
    return dict(model=model, mode=first['mode'], bayer=first['bayer'],
                excluded=Counter(row['reason'] for row in plan['files'] if row['reason']),
                files=plan['files'], isos=rows, pair_measurements=measurements)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('probe', type=Path)
    parser.add_argument('catalogue', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('sources', type=Path, nargs='+')
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Output already exists')
    catalogue = json.loads(args.catalogue.read_text(encoding='utf-8'))
    with tempfile.TemporaryDirectory(prefix='threshold-pairs-',
                                     dir=args.probe.resolve().parent.parent) as scratch:
        cameras = [run(source, args.probe.resolve(), catalogue, Path(scratch)) for source in args.sources]
    evidence = dict(schema_version=1, data_version=1, campaign_id=args.output.stem,
                    measured_at_utc=datetime.now(timezone.utc).isoformat(),
                    probe_sha256=digest(args.probe), catalogue_sha256=digest(args.catalogue),
                    script_sha256=digest(Path(__file__)), numpy_version=np.__version__,
                    policy_columns=['quadrant_limit', 'drift_limit', 'minimum_fit_levels'],
                    policies=POLICIES, screen_columns=['quadrant_limit', 'drift_limit'], screens=SCREENS,
                    shared_reserved_screen=[None, .03],
                    cameras=cameras)
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(evidence, out, indent=2, allow_nan=False)
        out.write('\n')


if __name__ == '__main__':
    main()
