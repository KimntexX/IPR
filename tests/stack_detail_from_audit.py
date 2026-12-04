"""Measure a real IPR stack and its sharpest constituent on fixed scene features."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path

import numpy as np

from analysis.render import RenderServer
from stack_detail_audit import edge_metrics, flat_metrics, luminance, sha256


MTF50 = 'mtf50_cycles_per_native_pixel'


def project(points, transform):
    p = np.column_stack((points, np.ones(len(points)))) @ transform.T
    with np.errstate(divide='ignore', invalid='ignore'):
        xy = p[:, :2] / p[:, 2:]
    if not np.isfinite(xy).all():
        raise ValueError('Measurement lies outside the registered frame')
    return xy


def containing_rect(points, margin):
    low = np.floor(points.min(axis=0)).astype(int) - margin
    high = np.ceil(points.max(axis=0)).astype(int) + margin
    return [*map(int, low), *map(int, high - low)]


def locate_edge(rgb, segment, search=8):
    """Fit the same edge near the projected manual segment, without resampling."""
    data = luminance(rgb)
    major = int(np.argmax(abs(segment[1] - segment[0])))
    if major == 1:
        data, segment = data.T, segment[:, ::-1]
    segment = segment[np.argsort(segment[:, 0])]
    a, b = segment
    if b[0] - a[0] < 24:
        raise ValueError('The fixed edge segment is too short')
    x = np.arange(int(np.ceil(a[0])), int(np.floor(b[0])))
    predicted_y = a[1] + (b[1] - a[1]) / (b[0] - a[0]) * (x + .5 - a[0])
    gradients = np.diff(data, axis=0)
    offsets = np.arange(-search, search + 1)
    candidates = np.rint(predicted_y[:, None] - 1).astype(int) + offsets
    if candidates.min() < 0 or candidates.max() >= gradients.shape[0]:
        raise ValueError('Edge search is outside the measurement rectangle')
    raw_scores = gradients[candidates, x[:, None]]
    # Average along the provisional edge to keep noise from picking random pixels.
    padded = np.pad(raw_scores, ((5, 5), (0, 0)), mode='edge')
    scores = np.lib.stride_tricks.sliding_window_view(padded, 11, axis=0).mean(axis=-1)
    sign = np.sign(np.median(scores[np.arange(len(x)), np.argmax(abs(scores), axis=1)]))
    per_column = np.argmax(sign * scores, axis=1)
    y = candidates[np.arange(len(x)), per_column] + 1.
    # Trim isolated gradient outliers, then re-fit a straight line.
    fit = np.polyfit(x + .5, y, 1)
    residual = y - np.polyval(fit, x + .5)
    deviation = abs(residual - np.median(residual))
    keep = deviation <= max(1.0, 3 * float(np.median(deviation)))
    if not sign or np.count_nonzero(keep) < .75 * len(x):
        raise ValueError('No consistent edge near the supplied segment')
    fit = np.polyfit((x + .5)[keep], y[keep], 1)
    residual_rms = float(np.sqrt(np.mean((y[keep] - np.polyval(fit, (x + .5)[keep]))**2)))
    if residual_rms > 1:
        raise ValueError('The reference edge is insufficiently straight')
    middle = float(x.mean() + .5)
    line = [middle, float(np.polyval(fit, middle)), float(-fit[0]), 1.]
    return (line if major == 0 else [line[1], line[0], line[3], line[2]]), residual_rms


def inspect(server, source, segment, flat_corners, options, *, search=8):
    rect = containing_rect(segment, max(16, search + 2))
    rgb, header = server.working_rgb(source, rect, **options)
    line, residual = locate_edge(rgb, segment - rect[:2], search=search)
    _, _, w, h = rect
    # Keep the integration strip inside the traced section on its long axis.
    axis = int(np.argmax(abs(segment[1] - segment[0])))
    local_rect = [0, 0, w, h]
    along = max(16, search + 2)
    local_rect[axis] = along
    local_rect[axis + 2] -= 2 * along
    mtf = edge_metrics(rgb, local_rect, line, 1)
    if mtf[MTF50] is None:
        raise ValueError('MTF50 outside native Nyquist')
    flat = containing_rect(flat_corners, 0)
    flat_rgb, _ = server.working_rgb(source, flat, **options)
    noise = flat_metrics(flat_rgb, [0, 0, *flat[2:]], 1)
    return dict(edge_source_rect=rect, edge_integration_rect=local_rect,
                edge_line_in_rect=line, edge_fit_rms_px=residual,
                flat_source_rect=flat, edge=mtf, flat=noise,
                render_declaration=header['declaration'])


def compare(audit_path, sources, spec_path, server_path):
    spec = json.loads(spec_path.read_text(encoding='utf-8'))
    audit = json.loads(audit_path.read_text(encoding='utf-8'))
    if not audit['sources_intact'] or not audit['dng_round_trip']['reopened']:
        raise ValueError('The probe needs an intact audited source series and a readable stack.dng')
    dng = audit_path.parent / 'stack.dng'
    edge = np.asarray(spec['edge'], dtype=np.float64)
    x, y, w, h = spec['flat']
    flat = np.array([[x, y], [x + w, y], [x, y + h], [x + w, y + h]])
    origin = np.asarray(audit['common_area'][:2])
    outcomes = []
    with RenderServer(server_path) as server:
        for frame, digest in zip(audit['frames'], audit['sources_sha256'], strict=True):
            name = frame['source']
            source = sources / name
            if sha256(source) != digest:
                raise ValueError(f'Source has changed: {name}')
            record = dict(source=name, sha256=digest, used_in_stack=frame['used'])
            if frame['used']:
                transform = np.asarray(frame['reference_to_frame']).reshape(3, 3)
                try:
                    record.update(inspect(server, source, project(edge + origin, transform),
                                          project(flat + origin, transform),
                                          dict(lens_correction=True, chromatic_aberration=True)))
                except ValueError as exc:
                    record['measurement_refused'] = str(exc)
            outcomes.append(record)
        measurable = [record for record in outcomes if 'edge' in record]
        if not measurable:
            reasons = sorted({record.get('measurement_refused', 'rejected by stack') for record in outcomes})
            raise ValueError('No constituent has a measurable edge: ' + '; '.join(reasons))
        # Select before measuring the stack. A tie keeps the first file in acquisition order.
        best = max(measurable, key=lambda record: record['edge'][MTF50])
        stack = inspect(server, dng, edge, flat, dict(lens_correction=False, chromatic_aberration=False))
    return dict(
        methodology='Native constituents measured without resampling after mapping fixed physical regions. '
                    'The same edge is fitted near the projected segment. The highest eligible MTF50 wins.',
        region_spec=spec, stack_probe_sha256=sha256(audit_path), render_server_sha256=server.sha256,
        stack_sha256=sha256(dng), stack_metadata={k: audit[k] for k in (
            'candidate_revision', 'common_area', 'used_frames', 'seconds_stack_from_decoded', 'rejected_share')},
        best_single=best['source'], current_stack=stack, singles=outcomes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('audit', type=Path, help='JSON from iprStackAudit, beside stack.dng')
    parser.add_argument('sources', type=Path)
    parser.add_argument('regions', type=Path, help='JSON with edge segment and flat rectangle in stack coordinates')
    parser.add_argument('output', type=Path)
    parser.add_argument('--server', type=Path, required=True)
    args = parser.parse_args()
    result = compare(args.audit, args.sources, args.regions, args.server)
    proof = dict(schema_version=1, data_version=1, campaign_id=args.output.stem,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(),
                 source_revision_script_sha256=sha256(Path(__file__)),
                 metrics_sha256=sha256(Path(__file__).with_name('stack_detail_audit.py')),
                 numpy_version=np.__version__, **result)
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(proof, stream, indent=2, allow_nan=False)
        stream.write('\n')


if __name__ == '__main__':
    main()
