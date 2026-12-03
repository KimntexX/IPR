"""Reproduce the geometric coverage check from recorded RGB stack transforms."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path

import numpy as np

from bayer_drizzle import bayer_drizzle


def translation(xy):
    matrix = np.eye(3)
    matrix[:2, 2] = xy
    return matrix


def coverage_at(centre, matrices, frame_size):
    tile = 64
    reference_origin = np.rint(centre).astype(int) - tile // 2
    windows, transforms = [], []
    for matrix in matrices:
        mapped = matrix @ [*centre, 1.]
        source_centre = mapped[:2] / mapped[2]
        # Even positions give the same CFA phase at each crop's origin.
        source_origin = 2 * np.floor((source_centre - 48) / 2).astype(int)
        if (source_origin < 0).any() or (source_origin + 96 > frame_size).any():
            raise ValueError('The selected region is too close to the source edge')
        transforms.append(translation(-reference_origin) @ np.linalg.inv(matrix) @ translation(source_origin))
        windows.append(np.ones((96, 96), dtype=np.float64))
    result = {}
    for scale in (1, 2):
        _, weights = bayer_drizzle(windows, transforms, 'RGGB', (tile, tile), scale=scale, pixfrac=.8)
        median = np.median(weights, axis=(0, 1))
        result[f'x{scale}'] = dict(zero_share_rgb=(weights == 0).mean(axis=(0, 1)).tolist(),
                                   incomplete_rgb_share=float((weights == 0).any(axis=2).mean()),
                                   below_quarter_median_share_rgb=(weights < median / 4).mean(axis=(0, 1)).tolist(),
                                   median_weights_rgb=median.tolist())
    return dict(reference_xywh=[*reference_origin.tolist(), tile, tile], **result)


def audit(audit_path, regions_path):
    previous = json.loads(audit_path.read_text(encoding='utf-8'))
    regions = json.loads(regions_path.read_text(encoding='utf-8'))
    frames = [frame for frame in previous['frames'] if frame['used']]
    matrices = [np.array(frame['reference_to_frame']).reshape((3, 3)) for frame in frames]
    origin = np.asarray(previous['common_area'][:2])
    x, y, w, h = regions['flat']
    centres = {'edge': origin + np.asarray(regions['edge']).mean(axis=0),
               'flat': origin + [x + w / 2, y + h / 2],
               'centre': origin + np.asarray(previous['common_area'][2:]) / 2}
    measured = {label: coverage_at(centre, matrices, previous['frame_size'])
                for label, centre in centres.items()}
    return dict(scene=regions['scene'], alignment_sha256=hashlib.sha256(audit_path.read_bytes()).hexdigest(),
                regions_sha256=hashlib.sha256(regions_path.read_bytes()).hexdigest(),
                frames=[{k: row[k] for k in ('source', 'reference_to_frame', 'reference', 'residual_px')}
                        for row in frames], coverage=measured)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--series', type=Path, nargs=2, action='append', required=True,
                        metavar=('STACK_AUDIT', 'REGIONS'))
    args = parser.parse_args()
    proof = dict(schema_version=1, data_version=1, campaign_id=args.output.stem,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(),
                 numpy_version=np.__version__, drop_pixfrac=.8, tile_native_px=64,
                 methodology='Constant pixels with a common RGGB phase placed using the recorded RGB homographies. '
                             'Equal frame weights, no clipping or local refinement. Coverage simulation only. '
                             'The RGB transforms have not been independently qualified on the CFA.',
                 scenes=[audit(*paths) for paths in args.series])
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(proof, out, indent=2, allow_nan=False)
        out.write('\n')


if __name__ == '__main__':
    main()
