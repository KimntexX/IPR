"""Compare tests/lensfun_reference.py with the Lensfun library over its whole database.

    git clone https://github.com/lensfun/lensfun && git checkout COMMIT      (config/lensfun-database.json)
    cmake -S lensfun -B build && cmake --build build
    g++ -std=c++17 tests/lensfun_library_probe.cpp -o probe ... -llensfun
    probe lensfun/data/db 6960 4640 > library.tsv
    python tests/check_lensfun_library.py library.tsv lensfun/data/db 6960 4640 [--evidence FILE.json]

The library computes in single precision: at 4,000 pixels from the centre it rounds to 0.0005 pixel.
"""
import argparse
import json
from collections import defaultdict
from pathlib import Path

import numpy as np

import lensfun_reference as reference

COMMIT = json.loads((Path(__file__).resolve().parents[1] / 'config/lensfun-database.json').read_text(encoding='utf-8'))['commit']


def library_captures(path):
    """(maker, model, mount, lens crop, crop, focal, aperture, distance) and its eight rows."""
    capture, rows = None, []
    for line in Path(path).read_text(encoding='utf-8').splitlines():
        fields = line.split('\t')
        if fields[0] == 'lens':
            if capture:
                yield capture, np.array(rows)
            capture, rows = (*fields[1:4], *map(float, fields[4:])), []
        else:
            rows.append([float(field) for field in fields])
    if capture:
        yield capture, np.array(rows)


def measured_twice(lens):
    focals = [row.get('focal') for xml in lens.calibrations for row in reference.ET.fromstring(xml).findall('tca')]
    return len({float(focal) for focal in focals}) < len(focals)


def compare(lens, capture, rows, dimensions):
    crop, focal, aperture, distance = capture
    camera = reference.Camera('', (), '', crop)
    _, model = reference.prepare(lens, camera, reference.Capture(focal, aperture, distance))
    centre = reference.centre_for(lens, dimensions)
    asked = rows[:, :2] - centre
    radius = np.hypot(*asked.T)
    green = reference.distortion_radius(radius, model.get('distortion'), crop, dimensions)
    light = (reference.attenuation(radius, model['vignetting'], crop, dimensions)
             if 'vignetting' in model else np.ones(len(rows)))
    errors = {}
    for name, own, column in (('green', green, 2),
                              ('red', reference.tca_radius(green, model.get('tca'), crop, dimensions, 0), 4),
                              ('blue', reference.tca_radius(green, model.get('tca'), crop, dimensions, 1), 6)):
        mine = centre + asked * (own / radius)[:, None]
        errors[name] = float(np.max(np.hypot(*(mine - rows[:, column:column + 2]).T)))
    # IPR gives at most a gain of 4: further, the measure is not to be believed.
    trusted = light > .25
    errors['gain'] = float(np.max(np.abs(rows[trusted, 8] * light[trusted] - 1), initial=0))
    return errors, {kind: calibration.model for kind, calibration in model.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('library')
    parser.add_argument('database', type=Path)
    parser.add_argument('width', type=int)
    parser.add_argument('height', type=int)
    parser.add_argument('--evidence', type=Path)
    options = parser.parse_args()
    database = reference.load_database(sorted(options.database.glob('*.xml')))
    lenses = defaultdict(list)
    for lens in database.lenses:
        for name in set(lens.names):
            lenses[name, lens.mounts[0] if lens.mounts else '', f'{lens.crop:.4g}'].append(lens)
    worst = defaultdict(lambda: (0., None))
    values = defaultdict(list)
    models = defaultdict(int)
    compared = absent = ambiguous = 0
    twice = 0.
    for (maker, name, mount, lens_crop, *capture), rows in library_captures(options.library):
        found = lenses.get((name, mount, f'{lens_crop:.4g}'), [])
        if len(found) != 1:
            absent += not found
            ambiguous += len(found) > 1
            continue
        errors, used = compare(found[0], capture, rows, (options.width, options.height))
        if measured_twice(found[0]):
            # Two fringe measures at one focal length: the library mixes them in the order of its files.
            twice = max(twice, errors.pop('red'), errors.pop('blue'))
        compared += 1
        for kind, model in used.items():
            models[f'{kind} {model}'] += 1
        for key, error in errors.items():
            values[key].append(error)
            worst[key] = max(worst[key], (error, f'{maker} {name}, crop {capture[0]:g}, {capture[1]:g} mm'), key=lambda x: x[0])
    summary = {
        'schema': 1, 'lensfun_commit': COMMIT, 'image': [options.width, options.height],
        'captures_compared': compared, 'captures_of_lenses_listed_twice': ambiguous, 'captures_not_found': absent,
        'captures_by_model': dict(sorted(models.items())),
        'greatest_difference': {key: {'value': error, 'at': where} for key, (error, where) in sorted(worst.items())},
        'difference_99_9_percent': {key: float(np.quantile(errors, .999)) for key, errors in sorted(values.items())},
        'fringes_where_a_focal_length_is_measured_twice': twice,
        'units': {'green, red, blue': 'pixels', 'gain': 'relative'}}
    text = json.dumps(summary, indent=2, ensure_ascii=False)
    print(text)
    if options.evidence:
        options.evidence.write_text(text + '\n', encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
