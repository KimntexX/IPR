"""Recheck the preserved Canon noise results at their original input boundaries."""

import argparse
import json
from datetime import datetime, timezone
from pathlib import Path
from statistics import median

import numpy as np

from analysis.native import read_json, sha256


def canon_60d(reference, replay):
    originals = {row['file']: row['sha256'] for row in reference['inventory']}
    current = {row['file']: row['sha256'] for row in replay['inventory']}
    if originals != current:
        raise ValueError('60D capture inventory changed')
    if reference['isos'].keys() != replay['isos'].keys():
        raise ValueError('60D ISO coverage changed')
    results = []
    for iso, old in reference['isos'].items():
        new = replay['isos'][iso]
        if old['flat_pairs'] != new['flat_pairs'] or old['dark_pairs'] != new['dark_pairs']:
            raise ValueError(f'60D pairs changed at ISO {iso}')
        for site, (a, b) in enumerate(zip(old['positions'], new['positions'], strict=True)):
            before = a['fit_dark_read']
            after = b['fit_dark_read']
            if a['tiles_kept'] != b['tiles_kept']:
                raise ValueError(f'60D admitted tiles changed at ISO {iso} CFA {site}')
            results.append(dict(iso=int(iso), site=site, dark_pairs=new['dark_pairs'],
                                flat_levels=len({pair['exposure_s'] for pair in new['flat_pairs']}),
                                shot_before=before['shot_slope_dn'], shot_replay=after['shot_slope_dn'],
                                read_before=before['read_variance_dn2'], read_replay=after['read_variance_dn2']))
    return dict(input_boundary='136 RAW files, redecoded by the qualification bench',
                source_count=len(current), versions=replay['versions'], results=results)


def canon_r6(source):
    measurements = source['measurements']
    results = []
    for row in source['fits']:
        old = row.get('fit', {})
        if 'shot_slope_dn' not in old:
            continue
        group = [r for r in measurements if r['iso'] == row['iso'] and r['plane'] == row['plane']]
        dark = [r['temporal_variance_dn2'] for r in group if r['kind'] == 'dark' and r['exposure_s'] == .005]
        points = [r for r in group if r.get('fit_gate', {}).get('eligible')
                  and r['fit_gate']['split'] == 'training']
        signal = np.array([r['fit_gate']['signal_dn'] for r in points], dtype=np.float64)
        variance = np.array([r['temporal_variance_dn2'] for r in points], dtype=np.float64)
        read = median(dark)
        shot = max(0., float(np.dot(signal, variance - read) / np.dot(signal, signal)))
        results.append(dict(iso=row['iso'], site=row['plane'], training_points=len(points),
                            shot_before=old['shot_slope_dn'], shot_replay=shot,
                            read_before=old['read_variance_dn2'], read_replay=read,
                            training_levels=len({r['exposure_s'] for r in points}),
                            heldout_median_relative_error=old['median_relative_variance_error']))
    return dict(input_boundary='Historical paired CFA measurement rows, refit only',
                measurement_count=len(measurements), results=results)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('60d-reference', '60d-replay', 'r6-reference', 'output'):
        parser.add_argument('--' + option, type=Path, required=True)
    args = vars(parser.parse_args())
    baseline_60d, replay_60d, baseline_r6 = (args[key] for key in ('60d_reference', '60d_replay', 'r6_reference'))
    results = dict(eos60d=canon_60d(read_json(baseline_60d), read_json(replay_60d)),
                   eosr6iii=canon_r6(read_json(baseline_r6)))
    for camera in results.values():
        rows = camera['results']
        camera['max_absolute_shot_difference_dn'] = max(abs(r['shot_before']-r['shot_replay']) for r in rows)
        camera['max_absolute_read_difference_dn2'] = max(abs(r['read_before']-r['read_replay']) for r in rows)
    output = args['output']
    with output.open('x', encoding='utf-8') as stream:
        json.dump(dict(campaign_id=output.stem, schema_version=1, data_version=1,
                       measured_at_utc=datetime.now(timezone.utc).isoformat(),
                       analyzer='tests/replay_camera_noise.py', analyzer_version=1, protocol_version=1,
                       inputs={p.name: sha256(p) for p in (baseline_60d, replay_60d, baseline_r6)},
                       limits='Historical reproducibility only. The two corpora use different fits; neither readmits data on the proposed P2 gates.',
                       results=results), stream, indent=2, allow_nan=False)
        stream.write('\n')
    for key, value in results.items():
        print(key, len(value['results']), value['max_absolute_shot_difference_dn'],
              value['max_absolute_read_difference_dn2'])


if __name__ == '__main__':
    main()
