"""Acquire pinned neural SDKs or a validated model, never during CMake configure."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import tempfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def validate_source(item):
    if not isinstance(item.get('url'), str) or not item['url'].startswith('https://'):
        raise ValueError('A validated HTTPS asset URL is required')
    if not isinstance(item.get('sha256'), str) or not re.fullmatch(r'[0-9a-f]{64}', item['sha256']):
        raise ValueError('A validated SHA-256 is required; model export is not ready')


def fetch(item, destination):
    validate_source(item)
    destination = Path(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.is_file():
        with destination.open('rb') as existing:
            if hashlib.file_digest(existing, 'sha256').hexdigest() == item['sha256']:
                return
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as output:
            temporary = Path(output.name)
            digest = hashlib.sha256()
            with urllib.request.urlopen(item['url'], timeout=60) as response:
                if not response.url.startswith('https://'):
                    raise ValueError('Asset download redirected away from HTTPS')
                while block := response.read(1024 * 1024):
                    digest.update(block)
                    output.write(block)
            if digest.hexdigest() != item['sha256']:
                raise ValueError(f'Asset SHA-256 mismatch: {item.get("id", "model")}')
        temporary.replace(destination)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def unpack(archive, destination):
    destination = Path(destination).resolve()
    with zipfile.ZipFile(archive) as package:
        for entry in package.infolist():
            path = PurePosixPath(entry.filename.replace('\\', '/'))
            target = destination.joinpath(*path.parts).resolve()
            if not target.is_relative_to(destination) or path.is_absolute() or ':' in entry.filename:
                raise ValueError('Unsafe archive member')
        package.extractall(destination)


MANIFESTS = {'runtime': 'neural-runtime.json', 'model': 'neural-model.json', 'segmentation': 'segmentation-model.json'}


def load(kind, manifest=None):
    data = json.loads((manifest or ROOT / 'packaging' / MANIFESTS[kind]).read_text(encoding='utf-8'))
    if data.get('schema_version') != 1:
        raise ValueError('Unsupported neural asset manifest schema')
    return data


def fetch_runtime(data, output):
    for item in data['packages']:
        directory = item['directory']
        if not re.fullmatch(r'[a-zA-Z0-9._-]+', directory):
            raise ValueError('Unsafe package directory')
        archive = Path(output) / f'{directory}.nupkg'
        fetch(item, archive)
        unpack(archive, Path(output) / directory)


def fetch_segmentation(data, output):
    """The detection model's two graphs, as IPR_SEGMENTATION_MODEL_DIR reads them."""
    for part in ('encoder', 'decoder'):
        fetch({'id': f'{data.get("model_id", "segmentation")}-{part}', 'url': data.get(f'{part}_url'),
               'sha256': data.get(f'{part}_sha256')}, Path(output) / f'{part}.onnx')


def prepare(output):
    """Runtime, denoising model and detection model under output, each checked against its
    manifest. Returns the paths ci.py and CMake take."""
    output = Path(output)
    sdk, model, segmentation = output / 'sdk', output / 'model' / 'denoise.onnx', output / 'segmentation'
    fetch_runtime(load('runtime'), sdk)
    fetch(load('model'), model)
    fetch_segmentation(load('segmentation'), segmentation)
    return {'sdk': sdk, 'model': model, 'segmentation': segmentation}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kind', choices=['runtime', 'model', 'segmentation'])
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--manifest', type=Path)
    args = parser.parse_args()
    data = load(args.kind, args.manifest)
    if args.kind == 'model':
        fetch(data, args.output)
    elif args.kind == 'segmentation':
        fetch_segmentation(data, args.output)
    else:
        fetch_runtime(data, args.output)


if __name__ == '__main__':
    main()
