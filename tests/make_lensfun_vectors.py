"""Write tests/fixtures/lensfun-parity-v1.json: what src/profiles/LensfunCalibration.cpp must find and
compute, after tests/lensfun_reference.py.

    python tests/make_lensfun_vectors.py LENSFUN_DATABASE_FOLDER

The fixture holds the entries of a few cameras and lenses of Lensfun, as they are in its database at the
commit of config/lensfun-database.json, under CC BY-SA 3.0.
"""
import json
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

import numpy as np

import lensfun_reference as reference

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = json.loads((ROOT / 'config/lensfun-database.json').read_text(encoding='utf-8'))
FIXTURE = ROOT / 'tests/fixtures/lensfun-parity-v1.json'
CAMERAS = {'Canon EOS R6 Mark III', 'Canon EOS 60D', 'Canon PowerShot G12'}
LENSES = {'70-200mm F2.8 DG OS HSM | Sports 018', 'Canon EF 50mm f/1.8 STM', 'Canon EF-S 24mm f/2.8 STM',
          'Canon PowerShot G12 & compatibles (Standard)', 'Carl Zeiss Distagon T* 2.8/21 ZF.2',
          'Sigma 8mm f/3.5 EX DG Circular'}
MOUNTS = {'Canon RF', 'Canon EF-S', 'Canon EF'}
# Camera make and model, lens make and model as a decoder gives them; then captures
# (focal length, aperture, distance or 0) of an image (width, height).
SEARCHES = [
    (('Canon', 'EOS R6 Mark III', 'Sigma', '70-200mm F2.8 DG OS HSM | Sports 018'),
     [((70, 2.8, 3), (6960, 4640)), ((111, 4, 0), (4640, 6960)), ((200, 8, 25), (1740, 1160))]),
    (('Canon', 'Canon EOS 60D', '', 'Sigma 70-200mm f/2.8 DG OS HSM | Sports 018'), [((85, 5.6, 0), (5184, 3456))]),
    # Two entries: the small sensor's gives the light only, the large one's the rest.
    (('Canon', 'EOS 60D', 'Canon', 'EF50mm f/1.8 STM'), [((50, 2.2, 2), (5184, 3456)), ((50, 8, 0), (5184, 3456))]),
    (('Canon', 'EOS 60D', '', 'EF-S24mm f/2.8 STM'), [((24, 4, 1.5), (5184, 3456))]),
    (('Canon', 'PowerShot G12', '', 'fixed lens'), [((6.1, 2.8, 0), (3648, 2736)), ((19, 4, 0), (3648, 2736))]),
    (('Canon', 'EOS R6 Mark III', 'Carl Zeiss', 'Distagon T* 2.8/21 ZF.2'), [((21, 5.6, 0), (6960, 4640))]),
    # A projection no correction is computed for.
    (('Canon', 'EOS 60D', 'Sigma', '8mm f/3.5 EX DG Circular'), [((8, 5.6, 0), (5184, 3456))]),
    # Refused: a lens for small sensors, an unknown camera, an unknown lens, another maker's, no name.
    (('Canon', 'EOS R6 Mark III', '', 'EF-S24mm f/2.8 STM'), []),
    (('Canon', 'EOS 1234D', '', 'EF50mm f/1.8 STM'), []),
    (('Canon', 'EOS 60D', '', 'EF50mm f/1.4 USM'), []),
    (('Canon', 'EOS 60D', 'Tamron', 'EF50mm f/1.8 STM'), []),
    (('Canon', 'EOS 60D', '', ''), []),
]


def extract(folder):
    root = ET.Element('lensdatabase', version='2')
    for path in sorted(folder.glob('*.xml')):
        for node in ET.parse(path).getroot():
            name = node.findtext('name') if node.tag == 'mount' else node.findtext('model')
            if name in {'mount': MOUNTS, 'camera': CAMERAS, 'lens': LENSES}.get(node.tag, ()):
                root.append(node)
    ET.indent(root, ' ')
    return ET.tostring(root, encoding='unicode')


def radii(values):
    return [float(value) for value in values]


def vector(camera, lens, capture, dimensions):
    focal, aperture, distance = capture
    result = dict(focal=focal, aperture=aperture, distance=distance, image=list(dimensions),
                  centre=radii(reference.centre_for(lens, dimensions)))
    if lens.kind != 'rectilinear':
        return dict(result, corrected=False)
    crop, model = reference.prepare(lens, camera, reference.Capture(focal, aperture, distance or 1000.))
    asked = np.hypot(*dimensions) / 2 * np.array([0, .1, .35, .6, .85, 1])
    green = reference.distortion_radius(asked, model.get('distortion'), crop, dimensions)
    light = reference.attenuation(green, model['vignetting'], crop, dimensions) if 'vignetting' in model else np.ones(len(asked))
    return dict(result, corrected=True, kinds=sorted(model), asked=radii(asked), green=radii(green),
                red=radii(reference.tca_radius(green, model.get('tca'), crop, dimensions, 0)),
                blue=radii(reference.tca_radius(green, model.get('tca'), crop, dimensions, 1)), light=radii(light))


def expected(xml):
    """What each search finds in this extract, and what each capture computes."""
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 'extract.xml'
        path.write_text(xml, encoding='utf-8')
        database = reference.load_database([path])
    searches = []
    for (make, model, lens_make, lens_model), captures in SEARCHES:
        entry = dict(camera_make=make, camera_model=model, lens_make=lens_make, lens_model=lens_model)
        try:
            camera, lens = database.match(make, model, lens_model, lens_make)
        except ValueError:
            searches.append(dict(entry, found=False))
            continue
        searches.append(dict(entry, found=True, camera=camera.names[0], lens=lens.names[0], sets=len(lens.calibrations),
                             captures=[vector(camera, lens, *capture) for capture in captures]))
    if [search['found'] for search in searches] != [bool(captures) for _, captures in SEARCHES]:
        raise ValueError('A search finds what it should not, or nothing')
    return searches


def main():
    xml = extract(Path(sys.argv[1]))
    fixture = dict(schema=1, attribution=f"{MANIFEST['credit']}. {MANIFEST['licence']}, {MANIFEST['licence_url']}. "
                                         f"Extract of the database at commit {MANIFEST['commit']}.",
                   searches=expected(xml), xml=xml)
    FIXTURE.write_text(json.dumps(fixture, ensure_ascii=False, indent=1) + '\n', encoding='utf-8', newline='\n')
    print(FIXTURE, FIXTURE.stat().st_size, 'bytes')


if __name__ == '__main__':
    main()
