"""Compare what two builds of IPR read of the same RAW photos, before a change of LibRaw.

    python tests/compare_decoders.py BEFORE.exe AFTER.exe FOLDER... [--develop-every N] [--jobs N]
        [--calibrations BEFORE.json AFTER.json] [--evidence FILE.json]

Each program is a decoderParityProbe built with one version of the decoder. Every photo is read at the sensor;
one in N is also developed, with the calibration that goes with each version when they are given. A photo whose values differ in anything is named. RAW files are only read.
"""
import argparse
import hashlib
import json
import os
import subprocess
import tempfile
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

EXTENSIONS = {'.cr2', '.cr3', '.dng', '.nef', '.arw', '.raf', '.orf', '.rw2'}


def flat(value, prefix=''):
    """{'sensor': {'white': 1}} as {'sensor.white': 1}."""
    result = {}
    for key, entry in value.items():
        if isinstance(entry, dict):
            result.update(flat(entry, f'{prefix}{key}.'))
        else:
            result[prefix + key] = entry
    return result


def differences(before, after):
    """The names of the values that are not the same in both."""
    a, b = (flat({key: entry for key, entry in value.items() if key not in ('file', 'decoder')}) for value in (before, after))
    return sorted(key for key in a.keys() | b.keys() if a.get(key) != b.get(key))


def photos(folders):
    """One path per content: the corpus holds copies of the same photo."""
    seen, result = set(), []
    for folder in folders:
        for path in sorted(Path(folder).rglob('*')):
            if path.suffix.lower() in EXTENSIONS and path.is_file():
                with path.open('rb') as stream:
                    identity = (path.stat().st_size, hashlib.sha256(stream.read(1 << 20)).hexdigest())
                if identity not in seen:
                    seen.add(identity)
                    result.append(path)
    return result


def read(program, calibration, paths, develop):
    with tempfile.TemporaryDirectory() as folder:
        names = Path(folder) / 'list.txt'
        names.write_text('\n'.join(str(path) for path in paths), encoding='utf-8')
        done = subprocess.run([str(program), str(names)] + (['--develop', *calibration] if develop else []), capture_output=True, check=True)
    lines = [json.loads(line) for line in done.stdout.decode('utf-8').splitlines() if line.startswith('{')]
    if len(lines) != len(paths):
        raise RuntimeError(f'{program}: {len(lines)} answers for {len(paths)} photos')
    return lines


def compare(programs, calibrations, paths, develop, jobs):
    chunks = [paths[i:i + 8] for i in range(0, len(paths), 8)]
    with ThreadPoolExecutor(jobs) as pool:
        for before, after in pool.map(lambda chunk: [read(program, calibration, chunk, develop)
                                                                for program, calibration in zip(programs, calibrations)], chunks):
            yield from zip(before, after)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('before', type=Path)
    parser.add_argument('after', type=Path)
    parser.add_argument('folders', nargs='+', type=Path)
    parser.add_argument('--develop-every', type=int, default=10)
    parser.add_argument('--jobs', type=int, default=3)
    parser.add_argument('--calibrations', type=Path, nargs=2)
    parser.add_argument('--evidence', type=Path)
    options = parser.parse_args()
    paths = photos(options.folders)
    developed = paths[::options.develop_every]
    counts, refused, differing, decoders = Counter(), Counter(), defaultdict(list), (set(), set())
    programs = (options.before, options.after)
    calibrations = [[str(path.resolve())] for path in options.calibrations] if options.calibrations else [[], []]
    calibrated = Counter()
    for develop, chosen in ((False, paths), (True, developed)):
        for before, after in compare(programs, calibrations, chosen, develop, options.jobs):
            name = os.path.basename(before['file'])
            decoders[0].add(before['decoder'])
            decoders[1].add(after['decoder'])
            sensor = before['sensor']
            camera = f"{sensor.get('make', '')} {sensor.get('model', '')} {Path(name).suffix.lower()} {sensor.get('raw_mode', 'refused')}".strip()
            counts['developed' if develop else 'sensor', camera] += 1
            if 'error' in sensor:
                refused[camera] += 1
            if develop and after['develop'].get('calibrated_white'):
                calibrated[camera] += 1
            for key in differences(before, after):
                differing[key].append(name)
    report = {'schema': 1, 'decoders': [' '.join(sorted(versions)) for versions in decoders], 'photos': len(paths), 'developed': len(developed),
              'by_camera': {f'{kind}: {camera}': count for (kind, camera), count in sorted(counts.items())},
              'calibration_applied': dict(sorted(calibrated.items())),
              'refused_by_both_or_one': dict(refused),
              'values_that_differ': {key: {'photos': len(set(names)), 'examples': sorted(set(names))[:8]} for key, names in sorted(differing.items())}}
    text = json.dumps(report, indent=1, ensure_ascii=False)
    print(text)
    if options.evidence:
        options.evidence.write_text(text + '\n', encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
