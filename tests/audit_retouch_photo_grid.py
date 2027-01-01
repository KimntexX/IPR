"""Re-run the B3/B6 grid over controlled targets on two photographic backgrounds."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image, ImageDraw
import tifffile


FIXTURES = {'IMG_3135': ('EOS 60D', '.CR2', (.64, .50)),
            '6V1A9539': ('EOS R6 Mark III', '.CR3', (.78, .43))}
SIZE = 768
CASES = (
    ('dust', 'heal', .023, (394, 394), 'ellipse', (389, 389, 399, 399)),
    ('crossing_line', 'remove', .100, (384, 384), 'ellipse', (339, 356, 429, 412)),
    ('thin_boundary', 'heal', .052, (393, 378), 'polygon',
     ((284, 403), (361, 370), (394, 373), (483, 345), (483, 352), (395, 383), (361, 380), (287, 410))),
    ('edge_object', 'remove', .115, (15, 453), 'ellipse', (-55, 390, 58, 516)),
    ('large_object', 'remove', .190, (405, 412), 'ellipse', (203, 270, 607, 554)),
)


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def background(path, centre):
    with tifffile.TiffFile(path) as tiff:
        rgb = tiff.pages[0].asarray(maxworkers=2)
    if rgb.ndim != 3 or rgb.shape[2] != 3 or rgb.dtype != np.uint16:
        raise ValueError(f'Expected a full-size, 16-bit Lightroom TIFF: {path.name}')
    x, y = [int(fraction * extent) - SIZE // 2 for fraction, extent in zip(centre, rgb.shape[:2][::-1], strict=True)]
    crop = rgb[y:y + SIZE, x:x + SIZE]
    if crop.shape[:2] != (SIZE, SIZE):
        raise ValueError('The photographic crop clips the source border')
    return (crop >> 8).astype(np.uint8), [x, y, SIZE, SIZE]


def make_case(crop, case, photo, directory):
    label, kind, brush, point, shape, box = case
    clean = Image.fromarray(crop.copy())
    if label == 'crossing_line':
        # A known line is drawn under the target so its continuity can be measured.
        ImageDraw.Draw(clean).line([(219, 436), (546, 332)], fill=(37, 45, 50), width=4)
    truth = Image.new('L', clean.size)
    getattr(ImageDraw.Draw(truth), shape)(box, fill=255)
    image = clean.copy()
    image.paste((225, 77, 149), mask=truth)
    identifier = f'{photo}-{label}'
    files = {key: directory / f'{identifier}-{key}.png' for key in ('image', 'truth')}
    image.save(files['image'])
    truth.save(files['truth'])
    clicks = [[point[0] / (SIZE - 1), point[1] / (SIZE - 1), 1]]
    if label == 'thin_boundary':
        clicks.append([395 / (SIZE - 1), 391 / (SIZE - 1), 0])
    return dict(case=identifier, kind=kind, brush=brush, clicks=clicks,
                image=str(files['image']), truth=str(files['truth'])), np.asarray(clean), np.asarray(truth) > 127


def restoration(spec, clean, target, output):
    with Image.open(spec['image']) as image:
        before = np.asarray(image.convert('RGB')).astype(np.float32)
    with Image.open(output) as image:
        rendered = np.asarray(image.convert('RGB')).astype(np.float32)
    before_gap = abs(before - clean).mean(axis=2)
    after_gap = abs(rendered - clean).mean(axis=2)
    return dict(target_pixels=int(target.sum()), target_mae_before=float(before_gap[target].mean()),
                target_mae_after=float(after_gap[target].mean()),
                target_residual_p95=float(np.quantile(after_gap[target], .95)),
                outside_mae_after=float(after_gap[~target].mean()),
                outside_changed_over_two_levels=int(np.count_nonzero(after_gap[~target] > 2)))


def audit_case(spec, targets, directory, executable, models, env):
    identifier = spec['case']
    manifest = directory / f'{identifier}.json'
    manifest.write_text(json.dumps([spec]), encoding='utf-8')
    output = directory / identifier
    try:
        proc = subprocess.run([executable, models, manifest, output], capture_output=True,
                              env=env, timeout=100)
    except subprocess.TimeoutExpired:
        row = dict(case=identifier, kind=spec['kind'], status='timeout', timeout_seconds=100)
    else:
        if proc.returncode:
            row = dict(case=identifier, kind=spec['kind'], status='test-failed', exit_code=proc.returncode,
                       diagnostic=proc.stderr.decode('utf-8', errors='replace').strip().splitlines()[-4:])
        else:
            observed = json.loads((output / 'grid-result.json').read_text(encoding='utf-8'))
            if len(observed) != 1 or observed[0]['case'] != identifier:
                raise ValueError(f'Unexpected results for {identifier}')
            row = observed[0]
            if row['status'] == 'rendered':
                row['against_clean_photo'] = restoration(spec, *targets[identifier],
                                                         output / f'{identifier}-export.png')
    return {**row, 'brush': spec['brush'], 'clicks': spec['clicks'],
            'source_sha256': sha256(Path(spec['image'])), 'mask_truth_sha256': sha256(Path(spec['truth']))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('editor_test', type=Path)
    parser.add_argument('models', type=Path)
    parser.add_argument('scratch', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Output already exists')
    shots, specs, targets = {}, [], {}
    with tempfile.TemporaryDirectory(prefix='photo-grid-', dir=args.scratch.resolve()) as folder:
        directory = Path(folder)
        for stem, (camera, suffix, centre) in FIXTURES.items():
            path = args.base / 'neutre' / f'{stem}.tif'
            crop, region = background(path, centre)
            shots[stem] = dict(camera=camera, raw_sha256=sha256(args.base / (stem + suffix)),
                               neutral_tiff_sha256=sha256(path), crop_xywh=region)
            for case in CASES:
                spec, clean, mask = make_case(crop, case, stem, directory)
                specs.append(spec)
                targets[spec['case']] = (clean, mask)
        env = os.environ | {'QT_QPA_PLATFORM': 'offscreen', 'QT_QUICK_BACKEND': 'software'}
        observed = []
        for spec in specs:
            row = audit_case(spec, targets, directory, args.editor_test.resolve(), args.models.resolve(), env)
            print(row['case'], row['status'], flush=True)
            observed.append(row)
    proof = dict(schema_version=1, data_version=1, campaign_id=args.output.stem,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(), tested_engine='8bfd6ac',
                 model_id='sam21-tiny-ipr-2718-step8192', provider_policy='segmentation service default',
                 tool_sha256=sha256(args.editor_test), script_sha256=sha256(Path(__file__)),
                 model_sha256={part: sha256(args.models / f'{part}.onnx') for part in ('encoder', 'decoder')},
                 method='B3/B6 in ImageEditor. Identical 768px crops from real neutral photographs with controlled '
                        'overlays. The line under its occluder is a known test pattern. The TIFF, RAW and backgrounds '
                        'are never edited. These crops stay below the 2048px export search threshold.',
                 photos=shots, results=observed)
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(proof, out, indent=2, allow_nan=False)
        out.write('\n')


if __name__ == '__main__':
    main()
