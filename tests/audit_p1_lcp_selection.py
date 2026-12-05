"""Isolate the LCP-version change from the renderer change on two historical RAWs."""

import argparse
from datetime import datetime, timezone
import os
from pathlib import Path
from tempfile import TemporaryDirectory

from audit_opencv_exit import file_sha, metrics, render
from audit_p1_revalidation import camera_profile, camera_server, common_extent, write_json


def catalogue(parent, profile, lens):
    root = parent / lens.stem
    cameras = root / 'CameraProfiles/Camera/Canon EOS R6 Mark III'
    lenses = root / 'LensProfiles/1.0'
    cameras.mkdir(parents=True)
    lenses.mkdir(parents=True)
    (cameras / profile.name).symlink_to(profile)
    (lenses / lens.name).symlink_to(lens)
    return root


def state(source, tree, executable, root, lens):
    os.environ['IPR_ADOBE_CAMERARAW_DIR'] = str(root)
    with camera_server(tree, executable) as server:
        pixels, report = render(server, source, {'feature': 'lens-correction', 'value': 1})
    if report['lcp_sha256'] != file_sha(lens) or not report['lens_geometry_applied']:
        raise ValueError(f'Optical correction did not use {lens.name}: {report}')
    return pixels, report


def main(args):
    profile = camera_profile(args.adobe_root, 'EOS R6 Mark III')
    directory = args.adobe_root / 'LensProfiles/1.0/Canon'
    name = 'Canon (Canon RF 24-105mm F2.8 L IS USM Z)'
    lens1 = directory / f'{name} - RAW.lcp'
    lens2 = directory / f'{name} v2 - RAW.lcp'
    start = datetime.now(timezone.utc)
    results = []
    with TemporaryDirectory(prefix='p1-lcp-') as scratch:
        roots = [catalogue(Path(scratch), profile, profile_path) for profile_path in (lens1, lens2)]
        for image in ('6V1A0032.CR3', '6V1A9539.CR3'):
            source = args.base / image
            a, ref1 = state(source, args.reference_tree, args.reference, roots[0], lens1)
            b, dev1 = state(source, args.candidate_tree, args.candidate, roots[0], lens1)
            c, dev2 = state(source, args.candidate_tree, args.candidate, roots[1], lens2)
            result = dict(source=image, reference_lcp1=ref1, candidate_lcp1=dev1, candidate_lcp2=dev2,
                          same_extent=a.shape == b.shape == c.shape,
                          same_lcp=metrics(*common_extent(a, b)),
                          dev_lcp1_vs_lcp2=metrics(*common_extent(b, c)),
                          end_to_end=metrics(*common_extent(a, c)))
            print(image, {key: result[key]['p95_max_channel_dn16']
                          for key in ('same_lcp', 'dev_lcp1_vs_lcp2', 'end_to_end')}, flush=True)
            results.append(result)
    stamp = start.strftime('%Y%m%dT%H%M%SZ')
    write_json(args.evidence / f'p1-o6-lcp-selection-v001-{stamp}.json', dict(
        schema_version=1, data_version=1, measured_at_utc=start.isoformat(),
        analyzer='tests/audit_p1_lcp_selection.py', reference_commit=args.reference_commit,
        candidate_commit=args.candidate_commit, reference_sha256=file_sha(args.reference),
        candidate_sha256=file_sha(args.candidate), camera_neutral_sha256=file_sha(profile),
        recipe={'feature': 'lens-correction', 'value': 1}, results=results))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('reference', 'candidate', 'reference-tree', 'candidate-tree', 'base', 'adobe-root', 'evidence'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=True)
    for name in ('reference-commit', 'candidate-commit'):
        parser.add_argument('--' + name, required=True)
    main(parser.parse_args())
