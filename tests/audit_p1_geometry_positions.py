"""Measure photographic landmark shifts on the P1 preview and reduced-export pairs."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path

import numpy as np
from PIL import Image

from audit_opencv_exit import file_sha
from audit_p1_revalidation import write_json


def subpixel_peak(axis_values):
    a, b, c = axis_values
    curvature = a - 2 * b + c
    return float(np.clip((a - c) / (2 * curvature), -.5, .5)) if curvature < 0 else 0.0


def register_landmarks(preview_path, export_path):
    a, b = [np.asarray(Image.open(path).convert('RGBA')) for path in (preview_path, export_path)]
    if a.shape != b.shape:
        raise ValueError('The preview and reduced export must already share their pixel grid.')
    weights = np.array([.2126, .7152, .0722], dtype=np.float32)
    a8, b8 = (x[:, :, :3] @ weights for x in (a, b))
    opaque = (a[:, :, 3] == 255) & (b[:, :, 3] == 255)
    width, radius = 96, 4
    g = np.hanning(width)
    window = g[:, None] * g
    f = np.fft.fftfreq(width)
    frequency = np.hypot(f[:, None], f)
    band = (frequency >= .025) & (frequency <= .23)
    origin = width // 2
    center = slice(origin - radius, origin + radius + 1)
    shifts = []
    candidates = 0
    for y in range(0, a8.shape[0] - width + 1, 72):
        for x in range(0, a8.shape[1] - width + 1, 72):
            tile = np.s_[y:y+width, x:x+width]
            if not opaque[tile].all() or a8[tile].std() < 3 or b8[tile].std() < 3:
                continue
            candidates += 1
            c, d = [np.fft.fft2((patch - patch.mean()) * window) for patch in (a8[tile], b8[tile])]
            cross = np.conj(c) * d
            phase = np.where(band, cross / np.maximum(1e-12, np.abs(cross)), 0)
            response = np.fft.fftshift(np.fft.ifft2(phase).real)
            row, col = np.unravel_index(response[center, center].argmax(), (2 * radius + 1,) * 2)
            row, col = row + origin - radius, col + origin - radius
            if max(abs(row - origin), abs(col - origin)) == radius or response[row, col] * width**2 / band.sum() < .4:
                continue
            shifts.append([col - origin + subpixel_peak(response[row, col-1:col+2]),
                           row - origin + subpixel_peak(response[row-1:row+2, col])])
    if not shifts:
        return dict(status='no confident tile registrations', candidates=candidates, measured=None)
    d = np.asarray(shifts)
    distance = np.linalg.norm(d, axis=1)
    return dict(status='measured', candidates=candidates, retained=len(d),
                median_dx_dy_px=np.median(d, axis=0).tolist(),
                p50_px=float(np.quantile(distance, .50)), p95_px=float(np.quantile(distance, .95)),
                max_px=float(distance.max()))


def main(args):
    photo_proof = json.loads(args.geometry_json.read_text(encoding='utf-8'))
    now = datetime.now(timezone.utc)
    results = []
    for row in photo_proof['application']:
        if 'error' in row:
            results.append(dict(source=row['source'], status='application audit failed'))
            continue
        image = Path(row['source']).stem
        paths = [args.board / 'images' / f'{image}-application-{i}.png' for i in range(4)]
        measured = dict(source=row['source'], plain=register_landmarks(paths[0], paths[1]),
                        masked=register_landmarks(paths[2], paths[3]),
                        sample_hashes={p.name: file_sha(p) for p in paths})
        results.append(measured)
    write_json(args.evidence / f'p1-geometry-positions-v001-{now:%Y%m%dT%H%M%SZ}.json', dict(
        schema_version=1, data_version=1, measured_at_utc=now.isoformat(),
        analyzer='tests/audit_p1_geometry_positions.py', parent_geometry_proof=args.geometry_json.name,
        candidate=photo_proof['candidate'], numpy_version=np.__version__, results=results,
        method='Phase correlation on 96 × 96 opaque luma tiles, 72 px stride, Hann window, '
               '0.025–0.23 cycles/px, ±4 px search, interior normalized peak of at least 0.4, '
               'subpixel parabolic fit. Tile array shifts compare rendered texture.'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('geometry-json', 'board', 'evidence'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=True)
    main(parser.parse_args())
