"""Compare documented Canon CTMD samples with Lightroom XMP and TIFF renders.

Inputs are a local base folder, ExifTool 13.64 JSON (-n -a -G1), and the
filtered ExifTool -v3 output with each source name preceding its CTMD header.
Only the detached type 14 payload is read from the CR3. No image is written.
"""

import argparse
from datetime import datetime, timezone
import hashlib
import io
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

import cv2 as cv
import numpy as np
from PIL import ImageCms
import tifffile

from canon_embedded_lens import decode_lens_payload, r6_iii_full_frame_vignette_knots


CAMERA = 'Canon EOS R6 Mark III'
LENS = 'RF24-105mm F2.8 L IS USM Z'
CRS = '{http://ns.adobe.com/camera-raw-settings/1.0/}'
FIELDS = ('CameraProfile', 'CameraProfileDigest', 'WhiteBalance', 'Temperature', 'Tint', 'AutoLateralCA',
          'LensProfileDigest', 'LensProfileEnable', 'LensProfileIsEmbedded', 'LensProfileName',
          'LensProfileDistortionScale', 'LensProfileVignettingScale', 'SharpenRadius', 'Sharpness',
          'LuminanceSmoothing', 'ColorNoiseReduction', 'Exposure2012', 'Contrast2012', 'HasCrop')
BANDS = ((.15, .35), (.35, .55), (.55, .75), (.75, 1.))


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def payload_offsets(verbose):
    offsets = {}
    source = None
    data_line = False
    for line in verbose.splitlines():
        if line.strip().lower().endswith('.cr3'):
            source = Path(line.strip()).name
        elif 'Tag 0x000e (328 bytes)' in line and source:
            data_line = True
            continue
        if source and data_line:
            marker = re.match(r'^\|\s*([0-9a-f]+):', line, flags=re.IGNORECASE)
            if not marker or source in offsets:
                raise ValueError(f'Cannot identify a unique type 14 payload for {source}')
            offsets[source] = int(marker[1], 16)
            data_line = False
    return offsets


def camera_settings(xmp):
    root = ET.fromstring(xmp)
    state = next((node for node in root.iter() if CRS + 'LensProfileName' in node.attrib), None)
    perspective = next((node for node in root.iter()
                        if any(key.endswith('}RadialDistortParam1') for key in node.attrib)), None)
    vignette = next((node for node in root.iter() if node.tag.endswith('}VignetteModelPiecewiseParam')), None)
    settings = {} if state is None else {key: state.get(CRS + key) for key in FIELDS}
    geometry = {} if perspective is None else {key.rsplit('}', 1)[-1]: value
                                                for key, value in perspective.attrib.items()}
    knots = [] if vignette is None else [tuple(map(float, item.text.split(',')))
                                         for item in vignette.iter() if item.tag.endswith('}li')]
    return dict(settings=settings, geometry=geometry, vignette_knots=knots)


def verify_exiftool_row(data, row):
    expected = (data.positions[1:], data.peripheral_illumination, *data.curves_q14)
    keys = ('LensCorrectionPositions', 'PeripheralIlluminationCurve',
            'LensCorrectionCurve1', 'LensCorrectionCurve2', 'LensCorrectionCurve3')
    if len(data.positions) != row['Track4:LensCorrectionPoints']:
        raise ValueError('Mismatch in ExifTool point count')
    for key, values in zip(keys, expected, strict=True):
        if tuple(map(int, row[f'Track4:{key}'].split())) != values:
            raise ValueError(f'Payload at declared offset disagrees with ExifTool for {key}')


def read_camera_metadata(base, metadata, offsets):
    shots = {}
    for row in metadata:
        name = Path(row['SourceFile']).name
        raw = base / name
        focal = row['ExifIFD:FocalLength']
        identity = dict(camera=row['IFD0:Model'], lens=row['ExifIFD:LensModel'],
                        focal_mm=focal, f_number=row['ExifIFD:FNumber'], raw_sha256=sha256(raw))
        if identity['camera'] != CAMERA or identity['lens'] != LENS:
            shots[raw.stem] = {**identity, 'type14_present': name in offsets, 'scope': 'outside_camera_lens_pair'}
            continue
        offset = offsets[name]
        with raw.open('rb') as source:
            if offset < 12:
                raise ValueError(f'Invalid record offset for {name}')
            source.seek(offset - 12)
            framing = source.read(12)
            if len(framing) != 12 or int.from_bytes(framing[:4], 'little') != 340 or framing[4:6] != b'\x0e\x00':
                raise ValueError(f'Invalid type 14 framing for {name}')
            payload = source.read(328)
        data = decode_lens_payload(payload)
        verify_exiftool_row(data, row)
        knots = r6_iii_full_frame_vignette_knots(data, focal)
        shot = {**identity, 'type14_present': True, 'payload_offset_bytes': offset,
                'payload_sha256': hashlib.sha256(payload).hexdigest(),
                'positions_raw': data.positions, 'peripheral_illumination_raw': data.peripheral_illumination,
                'unknown_curves_q14_raw': data.curves_q14, 'vignette_knots': knots}
        xmp = raw.with_suffix('.xmp')
        if xmp.is_file():
            state = camera_settings(xmp.read_bytes())
            shot.update(sidecar_sha256=sha256(xmp), sidecar=state)
            if state['vignette_knots']:
                residuals = abs(np.asarray(knots) - np.asarray(state['vignette_knots']))
                shot['xmp_vignette_knot_max_abs_error'] = residuals.max(axis=0).tolist()
        shots[raw.stem] = shot
    return shots


def load_preview(path):
    with tifffile.TiffFile(path) as tiff:
        page = tiff.pages[0]
        state = camera_settings(page.tags[700].value)
        profile = ImageCms.ImageCmsProfile(io.BytesIO(page.tags[34675].value))
        if ImageCms.getProfileDescription(profile).strip() != 'sRGB IEC61966-2.1':
            raise ValueError(f'Expected an sRGB measurement export: {path.name}')
        image = page.asarray(maxworkers=2)
    if image.ndim != 3 or image.shape[-1] != 3 or image.dtype != np.uint16:
        raise ValueError(f'Expected a 16-bit RGB export: {path.name}')
    height, width = image.shape[:2]
    ratio = 2048 / max(height, width)
    resized = cv.resize(image, (round(width * ratio), round(height * ratio)), interpolation=cv.INTER_AREA)
    return resized, (width, height), state


def matched_points(off, on, dims, focal_mm):
    sift = cv.SIFT_create(nfeatures=6500, contrastThreshold=.015)
    gray = lambda image: cv.cvtColor((image >> 8).astype(np.uint8), cv.COLOR_RGB2GRAY)
    ko, do = sift.detectAndCompute(gray(off), None)
    kn, dn = sift.detectAndCompute(gray(on), None)
    matches = [best for best, next_best in cv.BFMatcher().knnMatch(dn, do, k=2)
               if best.distance < .72 * next_best.distance]
    off_xy = np.array([ko[m.trainIdx].pt for m in matches])
    on_xy = np.array([kn[m.queryIdx].pt for m in matches])
    half_size = (np.array(dims, dtype=float) - 1) / 2
    preview_centre = (np.asarray(on.shape[:2][::-1], dtype=float) - 1) / 2
    ratio = half_size / preview_centre
    source = (off_xy - preview_centre) * ratio
    target = (on_xy - preview_centre) * ratio
    radius = np.linalg.norm(target, axis=1)
    radial = (source * target).sum(axis=1) / np.maximum(radius ** 2, 1)
    tangential = np.abs((target[:, 0] * source[:, 1] - target[:, 1] * source[:, 0]) / np.maximum(radius, 1))
    good = (tangential < 3) & (np.abs(radial - 1) < .25) & (radius > 200)
    design = np.stack([(radius / (focal_mm * max(dims) / 36)) ** (2*i) for i in range(4)], axis=1)
    for _ in range(3):
        coeff = np.linalg.lstsq(design[good] * radius[good, None], (radial * radius)[good], rcond=None)[0]
        good &= np.abs((design @ coeff - radial) * radius) < 4
    if good.sum() < 30:
        raise ValueError('Insufficient verified optical correspondences')
    return off_xy[good], on_xy[good], radius[good], radial[good], half_size, len(matches)


def sRGB_patch_luma(preview, coordinates):
    rgb = preview.astype(np.float32) / 65535
    linear = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)
    y = cv.blur(linear @ np.array([.2126, .7152, .0722], dtype=np.float32), (5, 5))
    x_pts = np.clip(np.rint(coordinates[:, 0]).astype(int), 0, y.shape[1]-1)
    y_pts = np.clip(np.rint(coordinates[:, 1]).astype(int), 0, y.shape[0]-1)
    return y[y_pts, x_pts]


def measure_pair(off_path, on_path, shot):
    off, dims, off_xmp = load_preview(off_path)
    on, on_dims, on_xmp = load_preview(on_path)
    if dims != on_dims or off.shape != on.shape:
        raise ValueError(f'Different export dimensions for {on_path.name}')
    a, b = off_xmp['settings'], on_xmp['settings']
    changes = {key for key in a if a[key] != b[key]}
    if a['Sharpness'] == b['Sharpness'] == '0':
        changes.discard('SharpenRadius')
    if (changes != {'LensProfileEnable'}
            or a['LensProfileEnable'] != '0' or b['LensProfileEnable'] != '1'
            or b['LensProfileIsEmbedded'] != 'True' or b['AutoLateralCA'] != '0'
            or b['LensProfileDistortionScale'] != '100' or b['LensProfileVignettingScale'] != '100'):
        raise ValueError(f'Export settings differ beyond the embedded lens switch for {on_path.name}')
    focal = shot['focal_mm']
    off_xy, on_xy, r, radial, centre, matches = matched_points(off, on, dims, focal)
    g = on_xmp['geometry']
    scale = float(g['ScaleFactor'])
    k = [float(g[f'RadialDistortParam{i}']) for i in (1, 2, 3)]
    xmp_ratio = scale * (1 + sum(coeff * (r / (focal * max(dims) / 36)) ** (2*i)
                                  for i, coeff in enumerate(k, 1)))
    raw_positions = np.asarray(shot['positions_raw'])
    hypotheses = {'xmp_polynomial': xmp_ratio}
    for index, curve in enumerate(shot['unknown_curves_q14_raw'], 1):
        q14 = np.interp(r, raw_positions, np.asarray(curve) / 16384.)
        hypotheses[f'ctmd_curve_{index}_direct'] = scale * q14
        hypotheses[f'ctmd_curve_{index}_reciprocal'] = scale / q14
    discrepancies = {key: dict(median_abs_px=float(np.median(abs((value-radial)*r))),
                               p95_abs_px=float(np.quantile(abs((value-radial)*r), .95)))
                     for key, value in hypotheses.items()}
    yo, yn = sRGB_patch_luma(off, off_xy), sRGB_patch_luma(on, on_xy)
    photometric = (yo > .025) & (yo < .70) & (yn > .025) & (yn < .70)
    r_norm = r / np.linalg.norm(centre)
    bands = []
    for lower, upper in BANDS:
        band = (r_norm >= lower) & (r_norm < upper)
        valid = band & photometric
        bands.append(dict(range=[lower, upper], matches=int(band.sum()),
                          radial_ratio_median=float(np.median(radial[band])) if band.any() else None,
                          exposure_samples=int(valid.sum()),
                          rendered_y_delta_ev=float(np.median(np.log2(yn[valid]/yo[valid]))) if valid.any() else None))
    return dict(dimensions_wh=dims, srgb=True, preview_long_edge=2048, matches=matches,
                radial_inliers=len(r), bands=bands, geometry_discrepancies=discrepancies,
                tiff_off=dict(name=off_path.name, sha256=sha256(off_path), **off_xmp),
                tiff_on=dict(name=on_path.name, sha256=sha256(on_path), **on_xmp))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('exiftool_json', type=Path)
    parser.add_argument('exiftool_offsets', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Output already exists')
    cv.setNumThreads(3)
    shots = read_camera_metadata(args.base, json.loads(args.exiftool_json.read_text(encoding='utf-8-sig')),
                                 payload_offsets(args.exiftool_offsets.read_text(encoding='utf-8-sig')))
    pairs = {stem: measure_pair(args.base / 'neutre' / f'{stem}.tif',
                               args.base / 'objectif' / f'{stem}.tif', shots[stem])
             for stem in ('6V1A0032', '6V1A9539')}
    proof = dict(schema_version=1, data_version=1, measured_at_utc=datetime.now(timezone.utc).isoformat(),
                 base_revision='bf48c7d', exiftool_version='13.64', opencv_version=cv.__version__,
                 numpy_version=np.__version__, tifffile_version=tifffile.__version__,
                 script_sha256=sha256(Path(__file__)), raw_and_sidecars=shots, pixel_pairs=pairs)
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(proof, out, ensure_ascii=False, indent=2, allow_nan=False)
        out.write('\n')


if __name__ == '__main__':
    main()
