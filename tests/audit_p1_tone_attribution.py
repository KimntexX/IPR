"""Use the same DCP with DefaultBlackRender None in both P1 renderers."""

import argparse
from datetime import datetime, timezone
import os
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from audit_opencv_exit import file_sha, metrics, render
from audit_p1_revalidation import CASES, camera_profile, camera_server, write_json


def without_automatic_black(profile):
    data = profile.read_bytes()
    byte_order = {b'II': '<', b'MM': '>'}[data[:2]]
    offset, = struct.unpack_from(byte_order + 'I', data, 4)
    count, = struct.unpack_from(byte_order + 'H', data, offset)
    first = offset + 2
    last = first + 12 * count
    entries = [data[i:i+12] for i in range(first, last, 12)]
    def tag_id(entry):
        return struct.unpack_from(byte_order + 'H', entry)[0]

    entries = [entry for entry in entries if tag_id(entry) != 51110]
    entries.append(struct.pack(byte_order + 'HHIHH', 51110, 3, 1, 1, 0))
    directory = struct.pack(byte_order + 'H', len(entries)) + b''.join(sorted(entries, key=tag_id))
    tail = data[last:last+4]
    # Directory values outside each entry still point to their original offsets.
    padding = b'\x00' if len(data) % 2 else b''
    return data[:4] + struct.pack(byte_order + 'I', len(data) + len(padding)) + data[8:] + padding + directory + tail


def main(args):
    start = datetime.now(timezone.utc)
    profile = camera_profile(args.adobe_root, 'EOS 60D')
    source = args.base / 'IMG_7217.CR2'
    controls = {
        'neutre': {},
        **{key: CASES['tons'][key] for key in ('hautes-lumieres', 'noirs')},
        **{key: CASES['detail'][key] for key in ('clarte', 'voile-et-courbe', 'netteté', 'bruit-couleur')},
    }
    results = []
    with TemporaryDirectory(prefix='p1-dcp-') as name:
        adobe = Path(name)
        folder = adobe / 'CameraProfiles/Camera/Canon EOS 60D'
        folder.mkdir(parents=True)
        controlled = folder / profile.name
        controlled.write_bytes(without_automatic_black(profile))
        controlled_sha256 = file_sha(controlled)
        original_sha256 = file_sha(profile)
        manifests = []
        manifest_hashes = []
        for role, tree in (('reference', args.reference_tree), ('candidate', args.candidate_tree)):
            original = tree / 'config/raw-normalization.json'
            replacement = adobe / f'{role}-manifest.json'
            rule_text = original.read_text(encoding='utf-8')
            if original_sha256 not in rule_text:
                raise ValueError(f'The {role} manifest lacks the original camera profile identity.')
            replacement.write_text(rule_text.replace(original_sha256, controlled_sha256), encoding='utf-8')
            manifests.append(replacement)
            manifest_hashes.append(dict(original=file_sha(original), with_controlled_identity=file_sha(replacement)))
        os.environ['IPR_ADOBE_CAMERARAW_DIR'] = str(adobe)
        with (camera_server(args.reference_tree, args.reference, manifests[0]) as reference,
              camera_server(args.candidate_tree, args.candidate, manifests[1]) as candidate):
            for label, recipe in controls.items():
                a, before = render(reference, source, recipe)
                b, after = render(candidate, source, recipe)
                if before['dcp_profile'] != profile.stem or after['dcp_profile'] != profile.stem or a.shape != b.shape:
                    raise ValueError(f'Unexpected DCP or size for {label}.')
                if not before['raw_normalization'] or not after['raw_normalization']:
                    raise ValueError(f'Calibration was not applied for {label}.')
                score = metrics(a, b)
                results.append(dict(case=label, recipe=recipe, reference=before, candidate=after, metrics=score))
                print(label, score['p95_max_channel_dn16'], score['max_dn16'], flush=True)
    write_json(args.evidence / f'p1-o6-tone-attribution-v001-{start:%Y%m%dT%H%M%SZ}.json', dict(
        schema_version=1, data_version=1, measured_at_utc=start.isoformat(),
        analyzer='tests/audit_p1_tone_attribution.py', reference_commit=args.reference_commit,
        candidate_commit=args.candidate_commit, reference_sha256=file_sha(args.reference),
        candidate_sha256=file_sha(args.candidate), source=source.name, dcp_sha256=file_sha(profile),
        dcp_without_automatic_black_sha256=controlled_sha256, changed_dcp_tag=51110, dcp_tag_value=1,
        normalization_manifests=dict(reference=manifest_hashes[0], candidate=manifest_hashes[1]), results=results))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('reference', 'candidate', 'reference-tree', 'candidate-tree', 'base', 'adobe-root', 'evidence'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=True)
    for name in ('reference-commit', 'candidate-commit'):
        parser.add_argument('--' + name, required=True)
    main(parser.parse_args())
