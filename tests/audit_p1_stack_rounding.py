"""Isolate the grid quantization of the rough warp on one real stack frame."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path

import numpy as np

from audit_opencv_exit import file_sha
from audit_p1_revalidation import write_json


def sample_root_luminance(rgb, sx, sy):
    sx = np.clip(sx, 0, rgb.shape[1] - 1)
    sy = np.clip(sy, 0, rgb.shape[0] - 1)
    x, y = sx.astype(np.intp), sy.astype(np.intp)
    x1, y1 = np.minimum(x + 1, rgb.shape[1] - 1), np.minimum(y + 1, rgb.shape[0] - 1)
    u, v = sx - x, sy - y

    def luminance(iy, ix):
        samples = rgb[iy, ix]
        return np.sqrt(np.maximum(0, .25 * samples[..., 0] + .5 * samples[..., 1] + .25 * samples[..., 2]))

    return ((1 - v) * ((1 - u) * luminance(y, x) + u * luminance(y, x1))
            + v * ((1 - u) * luminance(y1, x) + u * luminance(y1, x1)))


def measure(rgb, matrix, box):
    left, top, width, height = box
    x, y = np.meshgrid(np.arange(left, left + width), np.arange(top, top + height))
    denominator = matrix[2, 0] * x + matrix[2, 1] * y + matrix[2, 2]
    sx = (matrix[0, 0] * x + matrix[0, 1] * y + matrix[0, 2]) / denominator
    sy = (matrix[1, 0] * x + matrix[1, 1] * y + matrix[1, 2]) / denominator
    exact = sample_root_luminance(rgb, sx, sy)
    quantized = sample_root_luminance(rgb, np.rint(sx * 32) / 32, np.rint(sy * 32) / 32)
    delta = np.abs(quantized - exact)
    peak_y, peak_x = np.unravel_index(delta.argmax(), delta.shape)
    return dict(roi_xywh=box, n=delta.size, p50=float(np.quantile(delta, .50)),
                p95=float(np.quantile(delta, .95)), max=float(delta.max()),
                maximum_xy=[int(left + peak_x), int(top + peak_y)])


def main(args):
    proof = json.loads(args.stack_proof.read_text(encoding='utf-8'))
    result, = [item for item in proof['results'] if item['series'] == 'EOS R6 Mark III - huit vues']
    candidate = result['audits']['candidate']
    source, = [item for item in candidate['frames'] if args.cache.name == item['source'] + '.rgb']
    if not source['used'] or source['reference']:
        raise ValueError('The selected source must be a non-reference view retained in the stack.')
    matrix = np.asarray(source['reference_to_frame']).reshape(3, 3)
    width, height = candidate['frame_size']
    rgb = np.memmap(args.cache, dtype='<f4', mode='r', offset=8, shape=(height, width, 3))
    if args.cache.stat().st_size != 8 + rgb.nbytes:
        raise ValueError('The cache extent does not match the reported stack source dimensions.')
    boxes = [[int(fraction * width) - 256, int(fraction * height) - 256, 512, 512]
             for fraction in (.25, .50, .75)]
    start = datetime.now(timezone.utc)
    records = [measure(rgb, matrix, box) for box in boxes]
    write_json(args.evidence / f'p1-stack-rounding-v001-{start:%Y%m%dT%H%M%SZ}.json', dict(
        schema_version=1, data_version=1, measured_at_utc=start.isoformat(),
        analyzer='tests/audit_p1_stack_rounding.py', parent_stack_proof=args.stack_proof.name,
        candidate_commit=proof['candidate_commit'], source=source['source'],
        camera_rgb_cache_sha256=file_sha(args.cache), transform=source['reference_to_frame'],
        metric='Absolute difference in square-root camera luminance. The same homography and camera RGB '
               'are sampled at exact positions and at positions rounded to 1/32 px. No local field or merge.',
        results=records))
    print(records)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stack-proof', 'cache', 'evidence'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=True)
    main(parser.parse_args())
