"""Compare stack and panorama audits on the documented P1 RAW series."""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

import numpy as np

from analysis.render import runtime_env
from audit_opencv_exit import file_sha, metrics, render
from audit_p1_revalidation import camera_server, common_extent, panels, write_board, write_index, write_json


def audit(tree, build, tool, folder, photos, temp, domain, extra):
    executable = build / tool
    print(domain, temp.name, photos[0], ' '.join(extra), flush=True)
    temp.mkdir()
    command = [str(executable), '--folder', str(folder), '--out', str(temp),
               '--evidence', str(temp), '--cache', str(temp / 'cache')]
    if domain == 'empilement':
        selected = temp / 'series'
        selected.mkdir()
        for photo in photos:
            (selected / photo).symlink_to(folder / photo)
        command[2] = str(selected)
        spool = temp / 'spool'
        spool.mkdir()
        command += ['--quick', '--no-turbulence', '--scratch', str(spool)]
    else:
        command += ['--names', ','.join(photos), '--label', 'panorama', '--rgb16']
    completed = subprocess.run(command + extra, cwd=tree, env=runtime_env(executable),
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=1800)
    if completed.returncode:
        message = completed.stderr.decode(errors='replace').replace(str(folder), '<corpus>')
        raise ValueError(f'{tool} exited with {completed.returncode}: {message[-900:]}')
    proof, = temp.glob('*.json')
    return json.loads(proof.read_text(encoding='utf-8'))


def stack_rgb(tree, build, temp):
    with camera_server(tree, build / 'iprRenderServer') as server:
        return render(server, temp / 'stack.dng', {})


def stack_aligned(before, after, box_a, box_b):
    ax, ay, aw, ah = box_a
    bx, by, bw, bh = box_b
    if before.shape[:2] != (ah, aw) or after.shape[:2] != (bh, bw):
        return None
    x, y = max(ax, bx), max(ay, by)
    end_x, end_y = min(ax + aw, bx + bw), min(ay + ah, by + bh)
    if end_x <= x or end_y <= y:
        return None
    return (before[y-ay:end_y-ay, x-ax:end_x-ax],
            after[y-by:end_y-by, x-bx:end_x-bx], [x, y, end_x-x, end_y-y])


def render_stack(args, temp, reports, case):
    before, declared_before = stack_rgb(args.reference_tree, args.reference_build, temp / 'reference')
    after, declared_after = stack_rgb(args.candidate_tree, args.candidate_build, temp / 'candidate')
    result = dict(reference_render=declared_before, candidate_render=declared_after)
    old, dev = reports['reference'], reports['candidate']
    result['same_sources'] = bool(old.get('sources_sha256') and old['sources_sha256'] == dev.get('sources_sha256'))
    reference_names = [[frame['source'] for frame in report['frames'] if frame['reference']]
                       for report in (old, dev)]
    result['reference_frames'] = reference_names
    same_reference = len(reference_names[0]) == 1 and reference_names[0] == reference_names[1]
    matched = stack_aligned(before, after, old['common_area'], dev['common_area']) if same_reference else None
    if matched is None:
        result['comparison'] = 'No common native coordinate frame established; top-left screen only.'
        a, b = common_extent(before, after)
    else:
        a, b, result['comparison_rect'] = matched
        result['comparison'] = 'Intersection by the reported native reference frame coordinates.'
    result['metrics'] = metrics(a, b)
    result['tail'] = tail_locations(a, b)
    if same_reference and old['frame_size'] == dev['frame_size']:
        result['coarse_alignment_delta_px'] = transform_differences(old['frames'], dev['frames'], old['frame_size'])
    if matched is not None:
        result['tail']['origin_in_reference_frame_xy'] = result['comparison_rect'][:2]
    return result, panels(args.output, case, a, b)


def transform_differences(before, after, size):
    x, y = np.meshgrid(*(np.linspace(.1 * n, .9 * n, 9) for n in size))
    grid = np.stack((x.ravel(), y.ravel(), np.ones(x.size)))
    right = {row['source']: row for row in after if row['used']}
    measures = []
    for row in before:
        if not row['used'] or row['source'] not in right:
            continue
        arrays = (row['reference_to_frame'], right[row['source']]['reference_to_frame'])
        a, b = [np.array(matrix).reshape(3, 3) @ grid for matrix in arrays]
        shift = np.linalg.norm(a[:2] / a[2] - b[:2] / b[2], axis=0)
        measures.append(dict(frame=row['source'], sample_points=x.size, p50=float(np.quantile(shift, .50)),
                             p95=float(np.quantile(shift, .95)), max=float(shift.max())))
    return measures


def tail_locations(before, after):
    over = {134: 0, 257: 0, 531: 0}
    peaks = []
    for y in range(0, before.shape[0], 128):
        tile_a, tile_b = before[y:y+128], after[y:y+128]
        difference = np.max(np.abs(tile_b.astype(np.int32) - tile_a), axis=2)
        for threshold in over:
            over[threshold] += int(np.count_nonzero(difference >= threshold))
        iy, ix = np.unravel_index(difference.argmax(), difference.shape)
        peaks.append(dict(x=int(ix), y=int(y + iy), dn16=int(difference[iy, ix]),
                          reference_rgb=tile_a[iy, ix].tolist(), candidate_rgb=tile_b[iy, ix].tolist()))
    return dict(pixels_at_or_above_dn16=over,
                strongest_pixel_per_128_row_band=sorted(peaks, key=lambda x: -x['dn16'])[:8])


def render_panorama(args, temp, case):
    rgb16_paths = [temp / role / 'panorama.rgb16' for role in ('reference', 'candidate')]
    before, after = [read_rgb16(path) for path in rgb16_paths]
    a, b = common_extent(before, after)
    result = dict(units='sRGB DN16 before file encoding', reference_shape=list(before.shape), candidate_shape=list(after.shape),
                  comparison='Common top-left canvas extent; includes placement differences.',
                  metrics=metrics(a, b))
    return result, panels(args.output, case, a, b)


def read_rgb16(path):
    with path.open('rb') as stream:
        width, height = np.fromfile(stream, dtype='<u4', count=2)
    return np.memmap(path, dtype='<u2', offset=8, mode='r', shape=(int(height), int(width), 3))


def run_series(args, domain, name, folder, photos, extra):
    with TemporaryDirectory(prefix='p1-assembly-') as directory:
        temp = Path(directory)
        tool = 'iprStackAudit' if domain == 'empilement' else 'iprPanoramaAudit'
        results = {
            role: audit(tree, build, tool + ('P1' if role == 'reference' and domain == 'panorama' else ''),
                        folder, photos, temp / role, domain, extra)
            for role, tree, build in (('reference', args.reference_tree, args.reference_build),
                                      ('candidate', args.candidate_tree, args.candidate_build))
        }
        picture_key = f'{domain}-{name}'
        measured, pictures = (render_stack(args, temp, results, picture_key) if domain == 'empilement'
                              else render_panorama(args, temp, picture_key))
    result = dict(series=name, photos=photos, extra_flags=extra, audits=results, render=measured)
    score = measured['metrics']
    units = measured.get('units', 'sRGB DN16')
    label = (f"Écart P50 / P95 / max : {score['p50_max_channel_dn16']} / "
             f"{score['p95_max_channel_dn16']} / {score['max_dn16']} {units}.")
    print(domain, name, label, flush=True)
    return result, (name, name, label, pictures)


def main(args):
    args.output.mkdir(parents=True, exist_ok=True)
    args.evidence.mkdir(parents=True, exist_ok=True)
    os.environ['IPR_ADOBE_CAMERARAW_DIR'] = str(args.adobe_root)
    os.environ['QT_QPA_PLATFORM'] = 'offscreen'
    timestamp = datetime.now(timezone.utc)
    stamp = timestamp.strftime('%Y%m%dT%H%M%SZ')
    common = dict(schema_version=1, data_version=1, measured_at_utc=timestamp.isoformat(),
                  analyzer='tests/audit_p1_assembly.py', environment=args.environment,
                  reference_commit=args.reference_commit, candidate_commit=args.candidate_commit,
                  reference_libraw=args.reference_libraw, candidate_libraw=args.candidate_libraw,
                  profile_catalogue={path.relative_to(args.adobe_root).as_posix(): file_sha(path)
                                     for path in sorted(args.adobe_root.rglob('*'))
                                     if path.suffix.casefold() in ('.dcp', '.lcp') and path.is_file()})
    burst60 = [f'IMG_{i}.CR2' for i in range(9429, 9433)]
    pano60 = [f'_MG_{i}.CR2' for i in range(7596, 7602)]
    series = {
        'empilement': [
            ('EOS 60D', args.stack60, burst60, ['--no-local']),
            ('EOS R6 Mark III', args.stackr6, [f'6V1A{i}.CR3' for i in range(9819, 9825)], ['--no-local']),
            ('EOS 60D - correction locale', args.stack60, burst60, []),
            ('EOS R6 Mark III - huit vues', args.stackr6, [f'6V1A{i}.CR3' for i in range(9819, 9827)], []),
        ],
        'panorama': [
            ('EOS 60D', args.panorama60, pano60, []),
            ('EOS 60D - optique désactivée', args.panorama60, pano60, ['--no-lens-profile']),
        ],
    }
    if args.panorama_r6:
        series['panorama'].append(('EOS R6 Mark III', args.panorama_r6[0], args.panorama_r6[1:], []))
    for domain, cases in series.items():
        if args.domain and domain != args.domain:
            continue
        results, boards = [], []
        tool = 'iprStackAudit' if domain == 'empilement' else 'iprPanoramaAudit'
        for name, folder, photos, extra in cases:
            try:
                result, board = run_series(args, domain, name, Path(folder), photos, extra)
                results.append(result)
                boards.append(board)
            except (OSError, ValueError, subprocess.TimeoutExpired) as exc:
                reason = str(exc).replace(str(folder), '<corpus>')
                print(domain, name, reason, flush=True)
                results.append(dict(series=name, photos=photos, error=reason))
        exclusions = []
        if domain == 'panorama' and not args.panorama_r6:
            exclusions.append(dict(camera='EOS R6 Mark III', case='vertical full-frame panorama',
                                   reason='No paired series was supplied to this run.'))
        write_json(args.evidence / f'p1-o6-{domain}-v001-{stamp}.json',
                   dict(common, domain=domain,
                        reference_tool_sha256=file_sha(args.reference_build / (tool + ('P1' if domain == 'panorama' else ''))),
                        candidate_tool_sha256=file_sha(args.candidate_build / tool), results=results,
                        exclusions=exclusions))
        write_board(args.output, domain, boards, args.output.name)
    write_index(args.output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('reference-build', 'candidate-build', 'reference-tree', 'candidate-tree',
                 'output', 'adobe-root', 'evidence', 'stack60', 'stackr6', 'panorama60'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=True)
    for name in ('reference-commit', 'candidate-commit', 'environment', 'reference-libraw', 'candidate-libraw'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--panorama-r6', nargs='+', metavar='PATH_OR_NAME')
    parser.add_argument('--domain', choices=('empilement', 'panorama'))
    main(parser.parse_args())
