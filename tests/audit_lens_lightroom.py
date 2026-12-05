"""Compare paired sRGB Lightroom TIFFs and IPR renders with and without optics."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re

import cv2
import numpy as np
from PIL import Image

from analysis.native import inspect, linearize, read_json, sha256


BANDS = ((0., .25), (.25, .50), (.50, .70), (.70, .85), (.85, 1.01))
STATES = ('ipr-off', 'ipr-on', 'lr-off', 'lr-on')
LR_SETTINGS = (
    'CameraProfile', 'CameraProfileDigest', 'WhiteBalance', 'Temperature', 'Tint', 'Exposure2012',
    'Contrast2012', 'Shadows2012', 'Highlights2012', 'Whites2012', 'Blacks2012', 'Texture',
    'Clarity2012', 'Dehaze', 'Vibrance', 'Saturation', 'Sharpness', 'LuminanceSmoothing',
    'ColorNoiseReduction', 'ProcessVersion', 'HasCrop', 'AutoLateralCA', 'LensProfileEnable',
    'LensProfileName', 'LensProfileIsEmbedded', 'LensProfileDigest', 'LensProfileDistortionScale',
    'LensProfileVignettingScale', 'LensManualDistortionAmount', 'VignetteAmount',
    'DistortionCorrectionAlreadyApplied', 'VignetteCorrectionAlreadyApplied',
)


def lightroom(path, enable):
    pixels, meta, _ = inspect(path)
    settings = meta['xmp_settings']
    required = dict(CameraProfile='Camera Neutral', WhiteBalance='As Shot', HasCrop='False',
                    AutoLateralCA='0', LensProfileEnable=str(int(enable)))
    if any(settings.get(k) != v for k, v in required.items()):
        raise ValueError(f'Unexpected Lightroom state: {path.name}, corrections={enable}')
    meta['xmp_settings'] = {key: settings.get(key) for key in LR_SETTINGS}
    meta['path'] = '/'.join(path.parts[-4:])
    with Image.open(path) as image:
        exif = image.getexif().get_ifd(34665)
        meta['capture'] = dict(focal_mm=float(exif[37386]), f_number=float(exif[33437]), lens=exif[42036])
    return pixels, meta


def luma(pixels):
    out = np.empty(pixels.shape[:2], dtype=np.float32)
    weights = np.array([.2126, .7152, .0722], dtype=np.float32)
    for top in range(0, len(pixels), 128):
        tile = pixels[top:top + 128, :, :3].astype(np.float32) / 65535
        out[top:top + 128] = linearize(tile) @ weights
    return out


def structural_view(image, size):
    reduced = cv2.resize(image, size, interpolation=cv2.INTER_AREA)
    reduced = np.log(np.maximum(reduced, .003))
    detail = reduced - cv2.GaussianBlur(reduced, (0, 0), 4)
    return np.clip(128 + detail * 90, 0, 255).astype(np.uint8)


def anchors_from(view):
    height, width = view.shape
    windows = []
    for top in range(0, height, 100):
        for left in range(0, width, 100):
            patch = view[top:top + 100, left:left + 100]
            points = cv2.goodFeaturesToTrack(patch, 12, .018, 12, blockSize=5)
            if points is not None:
                windows.append(points[:, 0, :] + np.array([left, top], dtype=np.float32))
    xy = np.concatenate(windows)
    return xy[(xy[:, 0] >= 20) & (xy[:, 0] < width-20) & (xy[:, 1] >= 20) & (xy[:, 1] < height-20)]


def reject_inconsistent_tracks(anchors, target, mask, size):
    # Low-order smooth field rejects isolated false matches in repeated structures.
    # Measurements still use the tracked coordinates, independent of this fit.
    x, y = (anchors / size - .5).T
    r2 = x*x + y*y
    fields = np.column_stack((np.ones_like(x), x, y, x*x, x*y, y*y,
                              x*r2, y*r2, x*r2**2, y*r2**2, x*r2**3, y*r2**3))
    for _ in range(4):
        if mask.sum() < 2 * fields.shape[1]:
            raise ValueError('Too few landmarks to screen the displacement field')
        coefficients = np.linalg.lstsq(fields[mask], target[mask], rcond=None)[0]
        errors = np.linalg.norm(fields @ coefficients - target, axis=1)
        mask &= errors <= max(1.5, 4 * np.median(errors[mask]))
    return mask


def track(reference, image, anchors):
    detector = cv2.SIFT_create(nfeatures=5000)
    ka, a = detector.detectAndCompute(reference, None)
    kb, b = detector.detectAndCompute(image, None)
    candidates = cv2.BFMatcher().knnMatch(a, b, k=2)
    pairs = [x for x, y in candidates if x.distance < .72*y.distance]
    if len(pairs) < 20:
        raise ValueError('Too few SIFT matches to initialize geometric tracking')
    source = np.float32([ka[m.queryIdx].pt for m in pairs])
    target = np.float32([kb[m.trainIdx].pt for m in pairs])
    h, inliers = cv2.findHomography(source, target, cv2.RANSAC, 3.)
    if h is None or np.count_nonzero(inliers) < 20:
        raise ValueError('Global registration failed')
    initial = cv2.perspectiveTransform(anchors[:, None, :], h)
    opts = dict(winSize=(25, 25), maxLevel=4, flags=cv2.OPTFLOW_USE_INITIAL_FLOW)
    forward, good, _ = cv2.calcOpticalFlowPyrLK(reference, image, anchors[:, None], initial, **opts)
    back, valid, _ = cv2.calcOpticalFlowPyrLK(image, reference, forward, anchors[:, None].copy(), **opts)
    xy = forward[:, 0]
    error = np.linalg.norm(back[:, 0] - anchors, axis=1)
    height, width = image.shape
    mask = ((good[:, 0] != 0) & (valid[:, 0] != 0) & (error <= .35)
            & (xy[:, 0] >= 8) & (xy[:, 0] < width-8) & (xy[:, 1] >= 8) & (xy[:, 1] < height-8))
    bidirectional = int(mask.sum())
    mask = reject_inconsistent_tracks(anchors, xy, mask, [width,height])
    return xy, mask, dict(sift_matches=len(pairs), homography_inliers=int(np.count_nonzero(inliers)),
                          accepted_round_trips=bidirectional, accepted_smooth_field=int(mask.sum()),
                          round_trip_limit_work_px=.35)


def describe(value):
    if len(value) == 0:
        return dict(n=0, median=None, p05=None, p95=None)
    low, med, high = np.percentile(value, (5, 50, 95))
    return dict(n=len(value), median=float(med), p05=float(low), p95=float(high))


def in_bands(values, radii):
    return [dict(inner=lo, outer=hi, **describe(values[(radii >= lo) & (radii < hi)])) for lo, hi in BANDS]


def match_luminance(images, xy, size):
    medians = {}
    for state, image in images.items():
        scale = np.array([image.shape[1], image.shape[0]]) / size
        coord = (xy[state] + .5) * scale - .5
        medians[state] = np.array([np.median(cv2.getRectSubPix(image, (17, 17), tuple(pt))) for pt in coord])
    # Keep the median linear luminance away from noise-floor and display clipping.
    valid = np.logical_and.reduce([(sample > .012) & (sample < .78) for sample in medians.values()])
    return medians, valid


def measure(images, extra=None):
    height, width = images['lr-on'].shape
    size = width//3, height//3
    cv2.setNumThreads(3)
    cv2.setRNGSeed(26)
    views = {key: structural_view(image, size) for key, image in images.items()}
    anchors = anchors_from(views['ipr-off'])
    coords, good, checks = {'ipr-off': anchors}, np.ones(len(anchors), bool), {}
    states = (*STATES[1:], 'ipr-on-sensor') if extra is not None else STATES[1:]
    for state in states:
        if state == 'ipr-on-sensor':
            views[state] = structural_view(extra, size)
        coords[state], valid, checks[state] = track(views['ipr-off'], views[state], anchors)
        good &= valid
    if good.sum() < 100:
        raise ValueError('Too few landmarks tracked in all four views')
    xy = {state: xy[good] for state, xy in coords.items()}
    center = np.array([(size[0]-1)/2, (size[1]-1)/2])
    scale = np.array([width, height]) / size
    radial = (xy['ipr-off'] - center) * scale
    radius = np.linalg.norm(radial, axis=1)
    radii = radius / np.linalg.norm(center * scale)
    direction = radial / np.maximum(radius[:, None], 1e-12)
    vectors = {}
    for app in ('ipr', 'lr'):
        vectors[app] = (xy[f'{app}-on'] - xy[f'{app}-off']) * scale
    control = (xy['lr-off'] - xy['ipr-off']) * scale
    central = radii < .4
    geometry = {}
    for state in ('ipr-on', 'ipr-on-sensor') if extra is not None else ('ipr-on',):
        corrected = (xy['lr-on'] - xy[state]) * scale
        similarity, _ = cv2.estimateAffinePartial2D(xy[state][central], xy['lr-on'][central],
                                                    method=cv2.RANSAC, ransacReprojThreshold=1.5)
        if similarity is None:
            raise ValueError('Central similarity fit failed')
        registered = cv2.transform(xy[state][:, None], similarity)[:, 0, :]
        residual = (xy['lr-on'] - registered) * scale
        geometry[state] = dict(unadjusted_norm_px=in_bands(np.linalg.norm(corrected,axis=1),radii),
                               central_similarity_work_units=similarity.tolist(),
                               after_central_similarity_norm_px=in_bands(np.linalg.norm(residual,axis=1),radii),
                               after_central_similarity_radial_px=in_bands((residual*direction).sum(axis=1),radii))
    geometry['uncorrected_control_norm_px'] = in_bands(np.linalg.norm(control,axis=1),radii)
    if extra is not None:
        images = {**images, 'ipr-on-sensor': extra}
        vectors['ipr_sensor'] = (xy['ipr-on-sensor'] - xy['ipr-off']) * scale
    lumas, exposure_mask = match_luminance(images, xy, size)
    corrected_radial = (xy['lr-on'] - center) * scale
    corrected_radii = np.linalg.norm(corrected_radial, axis=1) / np.linalg.norm(center * scale)
    center_valid = (corrected_radii < .25) & exposure_mask
    if center_valid.sum() < 10:
        raise ValueError('Too few centre samples for relative vignetting')
    gains = {app: np.log2(np.maximum(lumas[f'{app}-on'],1e-9) / np.maximum(lumas[f'{app}-off'],1e-9))
             for app in ('ipr','lr')}
    if extra is not None:
        gains['ipr_sensor'] = np.log2(np.maximum(lumas['ipr-on-sensor'],1e-9) / np.maximum(lumas['ipr-off'],1e-9))
    centre_gains = {app: float(np.median(gain[center_valid])) for app, gain in gains.items()}
    relative = {app: gain - centre_gains[app] for app, gain in gains.items()}
    compared = {**relative, 'ipr_minus_lr': relative['ipr'] - relative['lr']}
    if extra is not None:
        compared['ipr_sensor_minus_lr'] = relative['ipr_sensor'] - relative['lr']
    zones = {'top_left': (-1, -1), 'top_right': (1, -1), 'bottom_left': (-1, 1), 'bottom_right': (1, 1)}
    corner = {}
    for key, sign in zones.items():
        sample = (corrected_radii >= .85) & exposure_mask & np.all(corrected_radial * sign > 0, axis=1)
        corner[key] = {app: describe(values[sample]) for app, values in compared.items()}
    rows = []
    for index, r in enumerate(radii):
        rows.append(dict(radius=float(r), lr_corrected_radius=float(corrected_radii[index]),
                         work_xy={state: pts[index].tolist() for state, pts in xy.items()},
                         linear_y={state: float(samples[index]) for state, samples in lumas.items()},
                         ev_sample_accepted=bool(exposure_mask[index])))
    return dict(work_resolution=list(size), native_reference_resolution=[width,height], track_checks=checks,
                matched_landmarks=len(rows), initial_landmarks=len(anchors), radii_definition='Distance to image centre / centre to corner',
                movement_radial_px={app: in_bands((vector*direction).sum(axis=1),radii)
                                    for app,vector in vectors.items()},
                geometry=geometry,
                vignette=dict(centre_gain_ev=centre_gains, radius_frame='Corrected Lightroom image',
                              max_eligible_radius=float(corrected_radii[exposure_mask].max()),
                              centre_relative_ev={app: in_bands(value[exposure_mask],corrected_radii[exposure_mask])
                                                  for app,value in compared.items()},
                              corners_centre_relative_ev=corner), points=rows)


def compare_with_experiment(sources, previous):
    prior = previous['sources']
    for state in ('lr-off', 'lr-on'):
        if prior[state]['sha256'] != sources[state]['sha256']:
            raise ValueError(f'Lightroom reference changed: {state}')
    for state in ('ipr-off', 'ipr-on'):
        for field in ('source_sha256', 'settings', 'dcp_profile', 'lcp_sha256', 'raw_normalization'):
            if prior[state]['declaration'][field] != sources[state]['declaration'][field]:
                raise ValueError(f'IPR comparison changed {field}: {state}')
    return dict(campaign_id=previous['campaign_id'],
                neutral_pixel_hash_matches=prior['ipr-off']['sha256'] == sources['ipr-off']['sha256'],
                corrected_pixel_hash_matches_36mm_experiment=(
                    prior['ipr-on-sensor']['sha256'] == sources['ipr-on']['sha256']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('lr-off', 'lr-on', 'render-dir', 'output'):
        parser.add_argument('--'+key, required=True, type=Path)
    parser.add_argument('--engine-commit', required=True)
    parser.add_argument('--selection-log', type=Path, help='Optional trace from an instrumented build')
    parser.add_argument('--previous-proof', type=Path, help='Earlier 36 mm experiment to check against')
    parser.add_argument('--instrumentation-diff', type=Path)
    parser.add_argument('--sensor-render-dir', type=Path)
    parser.add_argument('--sensor-selection-log', type=Path)
    args = parser.parse_args()
    images, meta = {}, {}
    for key, file in [('lr-off',args.lr_off), ('lr-on',args.lr_on)]:
        pixels, meta[key] = lightroom(file, key == 'lr-on')
        images[key] = luma(pixels)
    keep = [key for key in LR_SETTINGS if key not in ('LensProfileEnable','DistortionCorrectionAlreadyApplied',
                                                       'VignetteCorrectionAlreadyApplied')]
    if any(meta['lr-on']['xmp_settings'][key] != meta['lr-off']['xmp_settings'][key] for key in keep):
        raise ValueError('Pair differs on audited Lightroom settings beyond the lens switch')
    if images['lr-off'].shape != images['lr-on'].shape:
        raise ValueError('Lightroom pair has mismatched resolutions')
    for key in ('ipr-off','ipr-on'):
        meta[key] = read_json(args.render_dir / (key+'.json'))
        images[key] = luma(np.load(args.render_dir / (key+'.npy'),mmap_mode='r'))
        declaration = meta[key]['declaration']
        expected = key == 'ipr-on'
        if (declaration['lens_geometry_applied'] != expected or declaration['lens_vignetting_applied'] != expected
                or declaration['chromatic_aberration_applied'] or 'Camera Neutral' not in declaration['dcp_profile']):
            raise ValueError(f'IPR {key} render did not apply the expected stage')
    selections = {'default': read_selection(args.selection_log)} if args.selection_log else None
    extra = None
    if args.sensor_render_dir:
        if selections is None or args.sensor_selection_log is None:
            parser.error('--sensor-render-dir requires both selection logs')
        sensor_off = read_json(args.sensor_render_dir / 'ipr-off.json')
        if sensor_off['sha256'] != meta['ipr-off']['sha256']:
            raise ValueError('Sensor-width override changed the lens-off control')
        meta['ipr-on-sensor'] = read_json(args.sensor_render_dir / 'ipr-on.json')
        original = meta['ipr-on']['declaration']
        override = meta['ipr-on-sensor']['declaration']
        for key in ('source_sha256', 'settings', 'lcp_sha256', 'raw_normalization',
                    'lens_geometry_applied', 'lens_vignetting_applied', 'chromatic_aberration_applied'):
            if original[key] != override[key]:
                raise ValueError(f'Optical experiment did not keep {key} fixed')
        extra = luma(np.load(args.sensor_render_dir / 'ipr-on.npy', mmap_mode='r'))
        selections['sensor_width_override'] = read_selection(args.sensor_selection_log)
    report = dict(campaign_id=args.output.stem, schema_version=1, data_version=1,
                  measured_at_utc=datetime.now(timezone.utc).isoformat(),
                  software=dict(engine_commit=args.engine_commit, platform='Windows MSVC 2022',
                                libraw='0.22.2', opencv_analysis_only=cv2.__version__),
                  analyzer='tests/audit_lens_lightroom.py', analyzer_version=1,analyzer_sha256=sha256(__file__),
                  protocol='P1/#26 paired control, structural registration and centre-relative EV',protocol_version=1,
                  method=dict(geometry='SIFT/RANSAC initialization, then tiled landmarks with bidirectional LK on local high-pass log luminance. A smooth field rejects isolated mismatches. Coordinates scaled to common Lightroom native pixel units. Central similarity fit uses r<0.4.',
                              ev='17x17 patches on matched landmarks. Linear sRGB Y, log2(on/off), centre median subtracted for each engine. Measures rendered gain with profile/curve in place. Positive radial motion is outward.',
                              ev_sample_range=[.012,.78], missing_corner_policy='Null statistics for empty selections'),
                  sources=meta,lcp_render_selection=selections,results=measure(images, extra))
    if args.instrumentation_diff:
        report['experiment_switches_diff'] = args.instrumentation_diff.read_text(encoding='utf-8')
    if args.previous_proof:
        previous = read_json(args.previous_proof)
        report['data_version'] = previous['data_version'] + 1
        report['supersedes_campaign_id'] = previous['campaign_id']
        report['analyzer_version'] = 2
        report['experiment_replay'] = compare_with_experiment(meta, previous)
    with args.output.open('x',encoding='utf-8') as stream:
        json.dump(report,stream,indent=2,ensure_ascii=False,allow_nan=False)
        stream.write('\n')


def read_selection(path):
    raw_log = path.read_bytes()
    encoding = 'utf-16' if raw_log.startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8'
    text = raw_log.decode(encoding, errors='replace')
    flat = ''.join(text.splitlines())
    selections = {}
    for tag, key in [('IPR_AUDIT_LCP ', 'entries'), ('IPR_AUDIT_LCP_SCALE ', 'scales')]:
        selections[key] = [json.JSONDecoder().raw_decode(record)[0] for record in flat.split(tag)[1:]]
    if not selections['entries']:
        raise ValueError('No IPR LCP selection declaration')
    selections['raw_format'] = [dict(zip(('equivalent_focal_mm', 'format', 'format_apsc',
                                         'raw_width', 'raw_height', 'visible_width', 'visible_height'),
                                        map(int, row)))
                                for row in re.findall(r'IPR_AUDIT_RAW_FORMAT ((?:\d+ +){6}\d+)', text)
                                for row in [row.split()]]
    return selections


if __name__ == '__main__':
    main()
