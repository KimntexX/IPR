"""Compare the last OpenCV tag with a candidate on fixed CR2 and CR3 scenes."""

import argparse
from contextlib import chdir
from datetime import datetime, timezone
import hashlib
import html
import json
import os
from pathlib import Path
import time

import numpy as np
from PIL import Image

from analysis.render import RenderServer


SCENES = {
    'IMG_7217.CR2': 'EOS 60D',
    '_MG_7597.CR2': 'EOS 60D',
    '6V1A0032.CR3': 'EOS R6 Mark III',
    '6V1A9539.CR3': 'EOS R6 Mark III',
}
STATES = (
    ('neutral', {}),
    ('shadows', {'feature': 'shadows', 'value': 50}),
    ('highlights', {'feature': 'highlights', 'value': -50}),
    ('texture', {'feature': 'texture', 'value': 50}),
    ('sharpness', {'sharpening': {'amount': 60, 'radius': 1.5, 'masking': 35}}),
    ('lens', {'feature': 'lens-correction', 'value': 1}),
    ('ca', {'feature': 'chromatic-aberration', 'value': 1}),
    ('warp', {'geometry': {'rotation': 11, 'vertical': 12, 'scale': 109,
                          'crop': [.09, .08, .82, .84]}}),
)
DECLARATION_FIELDS = ('dcp_profile', 'lcp_profile', 'lcp_sha256', 'raw_normalization',
                      'lens_geometry_applied', 'lens_vignetting_applied', 'chromatic_aberration_applied')


def file_sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def render(server, source, extra):
    state = {'op': 'render', 'source': str(source), 'feature': 'neutral', 'value': 0, **extra}
    start = time.monotonic()
    header = server._request(state)
    shape = (header['height'], header['width'], 3)
    if header['dtype'] != '<u2' or header['channels'] != 3 or np.prod(shape) * 2 != header['bytes']:
        raise ValueError('Unexpected render contract')
    data = server._read(header['bytes'])
    declared = header['declaration']
    stamp = {key: declared.get(key) for key in DECLARATION_FIELDS}
    if not declared.get('source_sha256'):
        raise ValueError('The renderer did not declare the source hash')
    stamp.update(shape=list(shape), qt_version=declared['qt_version'], source_sha256=declared['source_sha256'],
                 pixels_sha256=hashlib.sha256(data).hexdigest(), seconds=time.monotonic() - start)
    return np.frombuffer(data, dtype='<u2').reshape(shape), stamp


def metrics(before, after, neutral=None):
    # The histogram tracks maximum absolute channel difference per pixel.
    histogram = np.zeros(131071, np.int64)
    sums = np.zeros(3, np.float64)
    absolute = np.zeros(3, np.float64)
    squared = np.zeros(3, np.float64)
    h, w = before.shape[:2]
    for top in range(0, h, 128):
        tile = slice(top, top + 128)
        delta = after[tile].astype(np.int32) - before[tile]
        if neutral is not None:
            delta -= neutral[1][tile].astype(np.int32) - neutral[0][tile]
        sums += delta.sum(axis=(0, 1), dtype=np.float64)
        magnitude = np.abs(delta)
        absolute += magnitude.sum(axis=(0, 1), dtype=np.float64)
        squared += np.square(delta, dtype=np.float64).sum(axis=(0, 1))
        histogram += np.bincount(magnitude.max(axis=2).ravel(), minlength=len(histogram))
    total = h * w
    cdf = np.cumsum(histogram)
    p50, p95, p99 = [int(np.searchsorted(cdf, q * total)) for q in (.50, .95, .99)]
    return dict(pixels=total, mean_signed_dn16=(sums / total).tolist(),
                mae_dn16=(absolute / total).tolist(), rmse_dn16=np.sqrt(squared / total).tolist(),
                p50_max_channel_dn16=p50, p95_max_channel_dn16=p95, p99_max_channel_dn16=p99,
                max_dn16=int(np.flatnonzero(histogram)[-1]), identical_fraction=float(histogram[0] / total),
                above_1_255=float(histogram[258:].sum() / total),
                above_2_255=float(histogram[515:].sum() / total))


def write_panels(folder, key, before, after):
    files = []
    h, w = before.shape[:2]
    # Subsample before conversion, then use the same display reduction for both pictures.
    step = max(1, min(h, w) // 900)
    edge = min(h, w, 512) // 2
    center = np.s_[h//2-edge:h//2+edge, w//2-edge:w//2+edge]
    for name, data in (('old', before), ('dev', after)):
        thumb = Image.fromarray((data[::step, ::step] >> 8).astype(np.uint8))
        thumb.thumbnail((760, 620), Image.Resampling.LANCZOS)
        thumb.save(folder / f'{key}-{name}.jpg', quality=91)
        Image.fromarray((data[center] >> 8).astype(np.uint8)).save(folder / f'{key}-{name}-crop.png')
        files += [f'{key}-{name}.jpg', f'{key}-{name}-crop.png']
    delta = np.abs(after[center].astype(np.int32) - before[center]).max(axis=2)
    Image.fromarray(np.minimum(delta * 8 // 257, 255).astype(np.uint8)).save(folder / f'{key}-diff.png')
    files.append(f'{key}-diff.png')
    return files


def run(args):
    args.output.mkdir(parents=True, exist_ok=False)
    if args.adobe_root:
        os.environ['IPR_ADOBE_CAMERARAW_DIR'] = str(args.adobe_root)
    if args.calibration:
        os.environ['IPR_RAW_NORMALIZATION_MANIFEST'] = str(args.calibration)
    start = datetime.now(timezone.utc)
    cards = []
    entries = []
    for name in args.scenes:
        camera = SCENES[name]
        source = args.corpus / name
        if not source.is_file():
            raise FileNotFoundError(source)
        with chdir(args.reference_tree):
            reference = RenderServer(args.reference)
        with reference:
            with chdir(args.candidate_tree):
                candidate = RenderServer(args.candidate)
            with candidate:
                neutral = None
                for key, extra in STATES:
                    if key not in args.states:
                        continue
                    entry = dict(scene=name, expected_camera=camera, state=key, request=extra, errors={})
                    output = []
                    for role, server in (('reference', reference), ('candidate', candidate)):
                        try:
                            samples, entry[role] = render(server, source, extra)
                            output.append(samples)
                        except ValueError as exc:
                            entry['errors'][role] = str(exc).replace(str(source), name)
                    if not entry['errors']:
                        a, b = output
                        if key == 'neutral':
                            neutral = a, b
                        if a.shape == b.shape:
                            entry['encoded_srgb16'] = metrics(a, b)
                            if key in ('shadows', 'highlights', 'texture', 'sharpness') and neutral is not None:
                                entry['adjustment_delta'] = metrics(a, b, neutral)
                            if key in ('lens', 'ca'):
                                field = 'lens_geometry_applied' if key == 'lens' else 'chromatic_aberration_applied'
                                entry['requested_operation_applied_on_both'] = all(entry[r][field] for r in ('reference', 'candidate'))
                            if key in ('neutral', 'lens', 'warp', 'texture'):
                                label = f'{Path(name).stem}-{key}'
                                panels = write_panels(args.output, label, a, b)
                                captions = ('OpenCV', 'Candidat', 'OpenCV à 100 %', 'Candidat à 100 %', 'Écart ×8')
                                order = (0, 2, 1, 3, 4)
                                cards.append(f'<h2>{html.escape(label)}</h2><div class="row">' + ''.join(
                                    f'<figure><figcaption>{captions[i]}</figcaption><img loading="lazy" src="{panels[j]}"></figure>'
                                    for i, j in enumerate(order)) + '</div>')
                        else:
                            entry['geometry_mismatch'] = True
                    entries.append(entry)
                    print(name, key, entry.get('encoded_srgb16', {}).get('p95_max_channel_dn16'),
                          entry['errors'], flush=True)
    proof = dict(schema_version=1, data_version=1, campaign_id=args.output.name, measured_at_utc=start.isoformat(),
                 analyzer='tests/audit_opencv_exit.py', analyzer_version=1, protocol='P1/O6 common recipes',
                 protocol_version=1, reference=dict(commit=args.reference_commit, sha256=file_sha(args.reference)),
                 candidate=dict(commit=args.candidate_commit, sha256=file_sha(args.candidate)),
                 environment=args.environment, calibration_sha256=file_sha(args.calibration) if args.calibration else None,
                 alert_screen={'p95_dn16': 257, 'above_2_255_fraction': .01},
                 limits=['Screening metrics on encoded sRGB, not perceptual thresholds.',
                         'Differences between the last OpenCV tag and current dev can include other changes.',
                         'Per-case optic execution is read from declarations.'],
                 results=entries)
    with (args.output / 'result.json').open('x', encoding='utf-8') as stream:
        json.dump(proof, stream, indent=2, ensure_ascii=False, allow_nan=False)
    (args.output / 'index.html').write_text(
        '<!doctype html><meta charset=utf-8><title>IPR · P1</title><style>'
        'body{background:#1e2226;color:#eee;font:15px system-ui;margin:1.5rem}'
        '.row{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}'
        'figure{margin:0}img{max-width:100%}</style><h1>Sortie d’OpenCV</h1>'
        '<p>Comparaisons en sRGB. Les images sont appariées avant et après.</p>' + ''.join(cards), encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('reference', 'candidate', 'reference-tree', 'candidate-tree', 'corpus', 'output'):
        parser.add_argument('--' + name, type=lambda value: Path(value).resolve(), required=True)
    for name in ('reference-commit', 'candidate-commit', 'environment'):
        parser.add_argument('--' + name, required=True)
    for name in ('adobe-root', 'calibration'):
        parser.add_argument('--' + name, type=lambda value: Path(value).resolve())
    parser.add_argument('--scenes', nargs='+', choices=SCENES, default=list(SCENES))
    parser.add_argument('--states', nargs='+', choices=[key for key, _ in STATES],
                        default=[key for key, _ in STATES])
    run(parser.parse_args())
