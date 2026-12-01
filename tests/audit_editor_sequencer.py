"""Freeze or compare a pixel-exact editor sequencer baseline on the Canon corpus."""

import argparse
from datetime import datetime, timezone
from hashlib import sha256
import json
from pathlib import Path
import subprocess

from analysis.native import read_json, sha256 as file_sha256
from analysis.render import RenderServer, runtime_env
from audit_foundation_parity import SIGNED, STATES


SCENES = ('IMG_7217.CR2', '_MG_7597.CR2', '6V1A0032.CR3', '6V1A9539.CR3')
SMOKE = ('IMG_7217.CR2', '6V1A0032.CR3')
E3_SCENES = dict(source='6V1A0032.CR3', recipient='IMG_7217.CR2')
E3_EXPORTS = (
    ('single', 'JPEG'), ('single', 'PNG'), ('single', 'TIFF'), ('single', 'DNG'),
    ('apply-source', 'sidecar'), ('apply-recipient', 'sidecar'),
    ('batch-source', 'TIFF'), ('batch-recipient', 'TIFF'),
)
GEOMETRY = dict(rotation=11, vertical=12, scale=109, crop=[.09, .08, .82, .84])
IGNORE_DECLARATION = {'created_at_utc', 'executable_sha256'}


def recipes(smoke):
    states = (('neutral', 0), ('texture', 50), ('lens-correction', 1)) if smoke else (
        *STATES, ('lens-correction', 1), ('chromatic-aberration', 1),
    )
    for feature, value in states:
        yield f'{feature}:{value}', dict(feature=feature, value=value)
    if not smoke:
        for luma, chroma in SIGNED:
            yield f'signed:{luma}:{chroma}', dict(feature='neutral', value=0,
                                                 cameraDenoise=dict(luminance=luma, chrominance=chroma))
    yield 'geometry', dict(feature='neutral', value=0, geometry=GEOMETRY)


def render(server, photo, recipe):
    header = server._request(dict(op='render', source=str(photo), **recipe))
    width, height = header['width'], header['height']
    length = header['bytes']
    if (width <= 0 or height <= 0 or length != width * height * 6
            or header['channels'] != 3 or header['dtype'] != '<u2'):
        raise ValueError(f'Unexpected RGB16 render layout for {photo.name}')
    digest = sha256()
    while length:
        block = server._read(min(length, 1 << 20))
        digest.update(block)
        length -= len(block)
    declaration = {k: v for k, v in header['declaration'].items() if k not in IGNORE_DECLARATION}
    return dict(width=width, height=height, pixel_sha256=digest.hexdigest(),
                icc_sha256=sha256(header['icc_base64'].encode()).hexdigest(), declaration=declaration)


def probe_records(probe, command, photos, expected):
    result = subprocess.run([str(probe), command, *map(str, photos)],
                            env=runtime_env(probe), capture_output=True, text=True,
                            encoding='utf-8', errors='replace', timeout=1200)
    if result.returncode:
        raise RuntimeError(f'{command} failed ({result.returncode}):\n{result.stderr}')
    record = json.loads(result.stdout)
    names = tuple((row['state'], row['format']) for row in record)
    if names != expected:
        raise ValueError('Unexpected export scope')
    return record


def exports(probe, photo):
    expected = (('neutral', 'TIFF'), ('mask-geometry', 'preview-rgba8'),
                ('mask-geometry', 'TIFF'), ('mask-geometry', 'PNG'),
                ('mask-geometry', 'JPEG'), ('mask-geometry', 'sidecar'))
    return probe_records(probe, '--sequencer-export-audit', (photo,), expected)


def measure_e3(args):
    files = {role: (args.base / name).resolve(strict=True) for role, name in E3_SCENES.items()}
    source = {role: file_sha256(path) for role, path in files.items()}
    rows = probe_records(args.editor_probe, '--sequencer-e3-audit', files.values(), E3_EXPORTS)
    if source != {role: file_sha256(path) for role, path in files.items()}:
        raise ValueError('An E3 source changed')
    return dict(selection=dict(source_sha256=source, renders={}, exports=rows))


def measure(args):
    records = {}
    for scene in SMOKE if args.smoke else SCENES:
        photo = (args.base / scene).resolve(strict=True)
        source = file_sha256(photo)
        with RenderServer(args.server, timeout=150) as server:
            renders = {name: render(server, photo, config) for name, config in recipes(args.smoke)}
        record = dict(source_sha256=source, renders=renders, exports=exports(args.editor_probe, photo))
        if source != file_sha256(photo):
            raise ValueError(f'Source changed: {scene}')
        records[scene] = record
        print(f'{scene} · {len(renders)} renders, {len(record["exports"])} editor states', flush=True)
    return records


def differences(old, new):
    changes = []
    for scene in sorted(old.keys() | new.keys()):
        if scene not in old or scene not in new:
            changes.append(dict(scene=scene, state='missing coverage'))
            continue
        before, after = old[scene], new[scene]
        if before['source_sha256'] != after['source_sha256']:
            changes.append(dict(scene=scene, state='source'))
        for state in sorted(before['renders'].keys() | after['renders'].keys()):
            if before['renders'].get(state) != after['renders'].get(state):
                changes.append(dict(scene=scene, state=state))
        a = {(row['state'], row['format']): row for row in before['exports']}
        b = {(row['state'], row['format']): row for row in after['exports']}
        for state, format_name in sorted(a.keys() | b.keys()):
            key = state, format_name
            if a.get(key) != b.get(key):
                changes.append(dict(scene=scene, state=state, format=format_name))
    return changes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('editor-probe', 'base', 'output'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--server', type=Path)
    parser.add_argument('--revision', required=True)
    parser.add_argument('--baseline', type=Path)
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument('--smoke', action='store_true')
    scope.add_argument('--e3', action='store_true', help='Compare single exports, selection apply and TIFF batch only.')
    args = parser.parse_args()
    if not args.e3 and args.server is None:
        parser.error('--server is required except with --e3')
    if args.server is not None:
        args.server = args.server.resolve(strict=True)
    args.editor_probe = args.editor_probe.resolve(strict=True)
    if args.output.exists():
        raise FileExistsError(args.output)
    reference = read_json(args.baseline) if args.baseline else None
    if reference and (reference.get('smoke') != args.smoke or reference.get('e3', False) != args.e3):
        parser.error('The baseline must use the same scope')
    report = dict(campaign_id=args.output.stem, schema_version=1, data_version=1,
                  measured_at_utc=datetime.now(timezone.utc).isoformat(),
                  analyzer='tests/audit_editor_sequencer.py', analyzer_version=1,
                  analyzer_sha256=file_sha256(__file__), protocol_version=1,
                  revision=args.revision, executable_sha256=file_sha256(args.server) if args.server else None,
                  editor_probe_sha256=file_sha256(args.editor_probe),
                  smoke=args.smoke, e3=args.e3, recipe_requests=dict(recipes(args.smoke)) if not args.e3 else {},
                  comparison='Exact render pixels and declarations, preview pixels, complete export file bytes and sidecar observations.')
    if args.e3:
        report['selection'] = E3_SCENES
        report['records'] = measure_e3(args)
    else:
        report['records'] = measure(args)
    changed = differences(reference['records'], report['records']) if reference else []
    report['reference_campaign'] = reference['campaign_id'] if reference else None
    report['changes'] = changed
    report['status'] = 'different' if changed else ('passed' if reference else 'baseline')
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2, allow_nan=False)
        stream.write('\n')
    print(report['status'], len(changed), flush=True)
    return int(bool(changed))


if __name__ == '__main__':
    raise SystemExit(main())
