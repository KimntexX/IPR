"""Compare Lensfun XML predictions for the Sigma S018 with the #26 Moon pair."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

import numpy as np
import tifffile

from audit_embedded_lens_profile import camera_settings, sha256


MODEL = '70-200mm F2.8 DG OS HSM | Sports 018'
CAMERA = 'Canon EOS R6 Mark III'


def export_state(path, expected_hash):
    if sha256(path) != expected_hash:
        raise ValueError(f'Export differs from the #26 pair: {path.name}')
    with tifffile.TiffFile(path) as tiff:
        page = tiff.pages[0]
        tags = page.tags[34665].value
        numerator, denominator = tags['FocalLength']
        aperture_numerator, aperture_denominator = tags['FNumber']
        return dict(dimensions_wh=list(page.shape[:2][::-1]), lens=tags['LensModel'],
                    focal_mm=numerator / denominator,
                    aperture=aperture_numerator / aperture_denominator,
                    xmp=camera_settings(page.tags[700].value)['settings'])


def one(root, kind, name):
    return next(node for node in root.findall(kind) if node.findtext('model') == name)


def at_focal(rows, focal, model):
    return next(row for row in rows
                if float(row.get('focal')) == focal and row.get('model') == model)


def pa_coefficients(rows, focal, aperture, distance, focal_limits):
    terms, weights = [], []
    for row in rows:
        if row.get('model') != 'pa':
            raise ValueError('Unexpected Lensfun vignetting model')
        f, a, d = (float(row.get(key)) for key in ('focal', 'aperture', 'distance'))
        delta = np.linalg.norm(((f - focal) / np.ptp(focal_limits),
                                4 / a - 4 / aperture, .1 / d - .1 / distance))
        value = [float(row.get(f'k{i}')) for i in range(1, 4)]
        if delta < .0001:
            return np.array(value)
        terms.append(value)
        weights.append(delta ** -3.5)
    if max(weights) < 1:
        raise ValueError('Capture outside Lensfun calibration support')
    return np.average(terms, axis=0, weights=weights)


def ptlens_source(destination_radius, half_short_axis, coefficients, zoom=1.):
    a, b, c = coefficients
    d = 1 - a - b - c
    radius = destination_radius / zoom
    u = radius / (half_short_axis * d)
    return radius * (1 + (a * u**3 + b * u**2 + c * u) / d)


def inverse_radius(source_radius, half_short_axis, coefficients):
    lower, upper = 0., 2 * source_radius
    for _ in range(48):
        middle = (lower + upper) / 2
        if ptlens_source(middle, half_short_axis, coefficients) > source_radius:
            upper = middle
        else:
            lower = middle
    return (lower + upper) / 2


def audit(db, base, prior):
    lens_path, camera_path = db / 'slr-sigma.xml', db / 'mil-canon.xml'
    camera_root = ET.parse(camera_path).getroot()
    camera = one(camera_root, 'camera', CAMERA)
    lens = one(ET.parse(lens_path).getroot(), 'lens', MODEL)
    mounts = {node.text for node in lens.findall('mount')}
    rf_mount = next(node for node in camera_root.findall('mount') if node.findtext('name') == 'Canon RF')
    if 'Canon EF' not in mounts.intersection(node.text for node in rf_mount.findall('compat')):
        raise ValueError('Lensfun does not declare this adapter combination')
    off_path = base / 'objectif' / '6V1A0001-Off.tif'
    on_path = base / 'objectif' / '6V1A0001-On.tif'
    off = export_state(off_path, prior['sources'][off_path.name])
    on = export_state(on_path, prior['sources'][on_path.name])
    a, b = off['xmp'], on['xmp']
    if (off['lens'] != MODEL or on['lens'] != MODEL or off['dimensions_wh'] != on['dimensions_wh']
            or {key for key in a if a[key] != b[key]} != {'LensProfileEnable'}
            or (a['LensProfileEnable'], b['LensProfileEnable'], b['AutoLateralCA'],
                b['LensProfileIsEmbedded']) != ('0', '1', '0', 'False')):
        raise ValueError('Sigma exports do not isolate the LCP switch')

    focal = off['focal_mm']
    width, height = off['dimensions_wh']
    aspect = float(lens.findtext('aspect-ratio', '1.5'))
    crop_ratio = float(lens.findtext('cropfactor')) / float(camera.findtext('cropfactor'))
    full_diagonal = np.hypot(width, height)
    calibrated_half_short = full_diagonal / (2 * np.hypot(aspect, 1) * crop_ratio)
    calibration = lens.find('calibration')
    distortion = at_focal(calibration.findall('distortion'), focal, 'ptlens')
    if 'real-focal' in distortion.attrib or calibration.attrib:
        raise ValueError('This narrow study expects the S018 legacy calibration attributes')
    coefficients = tuple(float(distortion.get(key)) for key in ('a', 'b', 'c'))
    physical_border = ((width - 1) / 2, (height - 1) / 2, np.hypot(width - 1, height - 1) / 2)
    zoom = 1.001 * max(edge / inverse_radius(edge, calibrated_half_short, coefficients)
                      for edge in physical_border)

    # Reuse the versioned measurements of the same TIFF pair and LCP run.
    observation = prior['moon_sigma_70_200_s018_at_200mm']['results']['after (patch_lens_autoscale)']
    source_radius = observation['lr-off']['radius_px']
    destination_radius = inverse_radius(source_radius, calibrated_half_short, coefficients)
    vignette_rows = calibration.findall('vignetting')
    focal_limits = [float(row.get('focal')) for row in calibration.findall('distortion')]
    pa = pa_coefficients(vignette_rows, focal, off['aperture'], 1000., focal_limits)
    r = source_radius / (full_diagonal / (2 * crop_ratio))
    ev = float(-np.log2(1 + pa @ np.array([r**2, r**4, r**6])))
    tca = at_focal(calibration.findall('tca'), focal, 'poly3')
    return dict(database_files_sha256={path.name: sha256(path) for path in (lens_path, camera_path)},
                camera=CAMERA, camera_mount=camera.findtext('mount'), lens=MODEL, lens_mount='Canon EF',
                focus_proxy_m=1000, off=off, on=on, lensfun_geometry=dict(model='ptlens',
                    predicted_radius_no_fill_px=destination_radius,
                    predicted_radius_with_fill_px=destination_radius * zoom, zoom=zoom,
                    radial_shift_no_fill_percent=100 * (destination_radius / source_radius - 1),
                    radial_shift_with_fill_percent=100 * (destination_radius * zoom / source_radius - 1),
                    delta_from_lr_corrected_radius_px=destination_radius * zoom - observation['lr-on']['radius_px']),
                lensfun_vignetting=dict(model='pa', gain_at_subject_ev=ev,
                    gain_at_corner_ev=float(-np.log2(1 + pa.sum()))),
                lensfun_tca=dict(model='poly3', radius_factors=[float(tca.get(key)) for key in ('vr', 'vb')],
                                 empirically_validated=False),
                recorded_lr_and_lcp_measurements=observation,
                rendered_subject_ev={state: float(np.log2(observation[f'{state}-on']['mean_linear'] /
                                                       observation[f'{state}-off']['mean_linear']))
                                     for state in ('lr', 'ipr')})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lensfun_db', type=Path)
    parser.add_argument('lensfun_commit')
    parser.add_argument('base', type=Path)
    parser.add_argument('prior_proof', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if not re.fullmatch('[a-f0-9]{40}', args.lensfun_commit):
        parser.error('Expected the commit SHA of the Lensfun database')
    if args.output.exists():
        parser.error('Output already exists')
    prior = json.loads(args.prior_proof.read_text(encoding='utf-8'))
    result = audit(args.lensfun_db, args.base, prior)
    proof = dict(campaign_id=args.output.stem, schema_version=1, data_version=1, issue=26,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(),
                 input_proof=args.prior_proof.name, input_proof_sha256=sha256(args.prior_proof),
                 script_sha256=sha256(Path(__file__)), lensfun_commit=args.lensfun_commit,
                 lensfun_db_license='CC BY-SA 3.0', protocol='Existing #26 Moon pair, one radial position',
                 numpy_version=np.__version__, tifffile_version=tifffile.__version__, **result)
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(proof, stream, indent=2, allow_nan=False)
        stream.write('\n')


if __name__ == '__main__':
    main()
