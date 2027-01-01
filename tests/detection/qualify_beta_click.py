"""Evaluate the pinned beta click model and generate a C++ reference fixture."""

import argparse
from collections import Counter
from datetime import datetime, timezone
import json
from pathlib import Path
import sys

import numpy as np
import onnxruntime as ort
from PIL import Image, ImageOps
import torch
import torch.nn.functional as F

from export_sam21_onnx import Decoder, Encoder, choose, sha256, stability

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from export_adapted_sam21_onnx import load_adaptation
import export_sam21_onnx


def prepared(rgb):
    tensor = torch.from_numpy(rgb.copy()).permute(2, 0, 1)[None].float() / 255
    tensor = F.interpolate(tensor, (1024, 1024), mode='bilinear', align_corners=False, antialias=True)
    return (tensor - torch.tensor([.485, .456, .406])[None, :, None, None]) / torch.tensor(
        [.229, .224, .225])[None, :, None, None]


def prompts(clicks):
    clicks = np.asarray(clicks, np.float32)
    return clicks[None, :, :2] * 1024, clicks[None, :, 2].copy()


def mask_candidates(logits, width, height):
    tensor = torch.from_numpy(logits)[None]
    return F.interpolate(tensor, (height, width), mode='bilinear', align_corners=False)[0].numpy() > 0


def read_image(path):
    with Image.open(path) as image:
        oriented = ImageOps.exif_transpose(image).convert('RGB')
        oriented.thumbnail((1024, 1024), Image.Resampling.LANCZOS)
        return np.asarray(oriented)


def overlaps(masks, truth):
    valid = truth != 128
    foreground = truth == 255
    return [float(np.count_nonzero(mask & foreground) /
                  max(1, np.count_nonzero((mask & valid) | foreground))) for mask in masks]


def audit(truth, clicks, infer):
    h, w = truth.shape
    records = []
    for n in range(1, len(clicks) + 1):
        active = clicks[:n]
        xy, labels = prompts(active)
        logits, scores, object_score = infer(xy, labels)
        if not all(np.isfinite(plane).all() for plane in (logits, scores, object_score)):
            raise ValueError('Non-finite model output')
        masks = mask_candidates(logits, w, h)
        holds = [all(bool(mask[min(h - 1, int(y*h)), min(w - 1, int(x*w))]) == bool(label)
                     for x, y, label in active) for mask in masks]
        ious = overlaps(masks, truth)
        selected = choose(logits, scores, n)
        satisfied = [i for i, value in enumerate(holds) if value]
        records.append(dict(click_count=n, clicks=active, iou=ious, scores=scores.tolist(),
                            stability=stability(logits).tolist(), selected=selected,
                            highest_score=int(np.argmax(scores)), oracle=int(np.argmax(ious)),
                            object_score=float(np.asarray(object_score).item()), respects_clicks=holds,
                            ranked_valid=max(satisfied, key=lambda i: scores[i]) if satisfied else None))
    return records


def interior_click(region, used):
    """Find the center of a largest all-error square using summed area queries."""
    region = region.copy()
    height, width = region.shape
    for x, y, _ in used:
        region[min(height - 1, int(y*height)), min(width - 1, int(x*width))] = False
    if not region.any():
        return 0, None
    integral = np.pad(region.cumsum(0, dtype=np.int32).cumsum(1, dtype=np.int32), ((1, 0), (1, 0)))
    lo, hi = 1, min(region.shape) + 1
    while lo + 1 < hi:
        side = (lo + hi) // 2
        sums = integral[side:, side:] - integral[side:, :-side] - integral[:-side, side:] + integral[:-side, :-side]
        if np.any(sums == side * side):
            lo = side
        else:
            hi = side
    sums = integral[lo:, lo:] - integral[lo:, :-lo] - integral[:-lo, lo:] + integral[:-lo, :-lo]
    locations = np.argwhere(sums == lo * lo)
    y, x = locations[len(locations) // 2] + (lo - 1) // 2
    return lo, ((int(x) + .5) / width, (int(y) + .5) / height)


def simulated_corrections(truth, first, infer):
    height, width = truth.shape
    clicks = [first]
    for count in range(1, 4):
        points, labels = prompts(clicks)
        logits, estimates, _ = infer(points, labels)
        selected = choose(logits, estimates, count)
        prediction = mask_candidates(logits, width, height)[selected]
        if count == 3:
            break
        positive = interior_click((truth == 255) & ~prediction, clicks)
        negative = interior_click((truth == 0) & prediction, clicks)
        strength, location = max(positive, negative, key=lambda item: item[0])
        if strength == 0:
            break
        clicks.append((*location, int(positive[0] >= negative[0])))
    return audit(truth, clicks, infer)


def grid_cases():
    height, width = 384, 640
    y, x = np.ogrid[:height, :width]
    texture = np.sin(x/4) * np.cos(y/11)
    base = np.broadcast_to([143, 133, 108], (height, width, 3)) + (9*texture)[..., None]
    line = np.broadcast_to(np.abs(y - (153 + .22*x)) < 2, (height, width))
    definitions = (
        ('dust', (x - 306)**2 + (y - 186)**2 <= 5**2, [(306, 186, 1)], (49, 43, 35)),
        ('crossing_line', ((x - 295)/40)**2 + ((y - 220)/24)**2 <= 1,
         [(295, 220, 1), (310, 220, 1), (236, 205, 0)], (97, 45, 44)),
        ('fine_edge', (np.abs(y - (108 + .35*x)) <= 2) & (x >= 112) & (x <= 498),
         [(305, 215, 1), (140, 157, 1), (355, 242, 0)], (80, 93, 166)),
        ('image_edge', ((x - 623)/77)**2 + ((y - 224)/59)**2 <= 1,
         [(619, 224, 1), (561, 224, 1), (539, 224, 0)], (151, 77, 40)),
        ('large_region', ((x - 317)/206)**2 + ((y - 199)/157)**2 <= 1,
         [(317, 199, 1), (170, 200, 1), (112, 300, 0)], (102, 70, 40)),
    )
    for name, truth, clicks, tone in definitions:
        background = np.where(line[..., None], (49, 55, 66), base) if name == 'crossing_line' else base
        rgb = np.where(truth[..., None], np.asarray(tone) + (5*texture)[..., None], background)
        yield name, np.clip(rgb, 0, 255).astype(np.uint8), truth.astype(np.uint8) * 255, [
            ((px + .5) / width, (py + .5) / height, label) for px, py, label in clicks]


def click_decoder(decoder, contract, features):
    def infer(xy, labels):
        values = (*features, xy, labels, np.zeros((1, 1, 256, 256), np.float32), np.zeros(1, np.float32))
        inputs = dict(zip(contract['contract']['decoder_inputs'], values, strict=True))
        return tuple(output[0] for output in decoder.run(None, inputs))
    return infer


def summarize(records):
    summary = {}
    for count in sorted({row['click_count'] for row in records}):
        group = [r for r in records if r['click_count'] == count]
        selected = [r['iou'][r['selected']] for r in group]
        median = {rule: float(np.median([r['iou'][r[rule]] for r in group if r[rule] is not None]))
                  for rule in ('selected', 'highest_score', 'oracle')}
        thresholds = []
        for floor in (0, .5, .7, .8, .9, .95):
            passing = [r for r in group if r['ranked_valid'] is not None
                       and r['scores'][r['ranked_valid']] >= floor]
            thresholds.append(dict(floor=floor, retained=len(passing),
                                   below_iou_50=sum(r['iou'][r['ranked_valid']] < .5 for r in passing),
                                   below_iou_75=sum(r['iou'][r['ranked_valid']] < .75 for r in passing)))
        summary[str(count)] = dict(count=len(group), photo_count=len({r['photo_id'] for r in group}),
                                   median=median, chosen=dict(Counter(r['selected'] for r in group)),
                                   selected_below_iou_50=sum(v < .5 for v in selected),
                                   selected_violates_clicks=sum(not r['respects_clicks'][r['selected']] for r in group),
                                   thresholds=thresholds)
    return summary


def fixture(output, base, heads):
    model = load_adaptation(export_sam21_onnx, base, heads)
    encoder, decoder = Encoder(model).eval(), Decoder(model).eval()
    h, w = 384, 640
    y, x = np.ogrid[:h, :w]
    shape = ((x - 278) / 134) ** 2 + ((y - 193) / 92) ** 2 <= 1
    adjoining = ((x - 453) / 102) ** 2 + ((y - 195) / 88) ** 2 <= 1
    rgb = np.where(shape[..., None], (172, 66, 39),
                   np.where(adjoining[..., None], (93, 106, 164), (60, 85, 73)))
    rgb = np.clip(rgb + (9 * np.sin(x / 11) * np.cos(y / 6))[..., None], 0, 255).astype(np.uint8)
    cases = [[(.43, .50, 1)], [(.43, .50, 1), (.73, .52, 0)],
             [(.43, .50, 1), (.73, .52, 0), (.33, .65, 1)],
             [(.05, .08, 1), (.43, .50, 0)]]
    image = prepared(rgb)
    (rgb.astype(np.float32) / 255).tofile(output / 'image.bin')
    image.numpy().tofile(output / 'input.bin')
    lines = [f'{w} {h} {len(cases)}']
    trace = []
    with torch.inference_mode():
        features = encoder(image)
        for k, active in enumerate(cases):
            points, labels = prompts(active)
            raw, quality, score = decoder(*features, torch.from_numpy(points), torch.from_numpy(labels),
                                          torch.zeros(1, 1, 256, 256), torch.zeros(1))
            logits, estimates = raw[0].numpy(), quality[0].numpy()
            selected = choose(logits, estimates, len(active))
            logits.tofile(output / f'logits-{k}.bin')
            mask = mask_candidates(logits, w, h)[selected]
            (mask.astype(np.uint8) * 255).tofile(output / f'mask-{k}.bin')
            lines.append(' '.join([str(len(active)), *(f'{px} {py} {label}' for px, py, label in active),
                                   str(selected), *(f'{v:.9f}' for v in estimates)]))
            trace.append(dict(clicks=active, coordinates_1024=points[0].tolist(), selected=selected,
                              predicted_iou=estimates.tolist(), object_score=float(score.item()),
                              mask_pixels=int(mask.sum()), mask_sha256=sha256(output / f'mask-{k}.bin')))
    (output / 'case.txt').write_text('\n'.join(lines) + '\n', encoding='ascii')
    return trace


def run(args):
    start = datetime.now(timezone.utc)
    output = args.output
    output.mkdir(parents=True, exist_ok=False)
    fixture_dir = output / 'cpp-reference'
    fixture_dir.mkdir()
    torch.set_num_threads(4)
    contract = json.loads(args.model_manifest.read_text(encoding='utf-8'))
    options = ort.SessionOptions()
    options.intra_op_num_threads = 4
    sessions = []
    for role in ('encoder', 'decoder'):
        path = args.models / f'{role}.onnx'
        if sha256(path) != contract[f'{role}_sha256']:
            raise ValueError(f'{role} hash differs from pinned production manifest')
        sessions.append(ort.InferenceSession(str(path), options, providers=['CPUExecutionProvider']))
    encoder, decoder = sessions
    rows = json.loads(args.corpus.read_text(encoding='utf-8'))['objects']
    records, corrected, excluded = [], [], []
    active_image = None
    for row in sorted(rows, key=lambda row: row['image']):
        if row['split'] != 'validation':
            raise ValueError('Expected a fixed validation corpus')
        picture_path, target = Path(row['image']), Path(row['truth'])
        if not picture_path.is_file() or not target.is_file():
            excluded.append(dict(object_id=row['object_id'], reason='missing local asset'))
            continue
        if picture_path != active_image:
            if sha256(picture_path) != row['source_sha256']:
                raise ValueError(f'Changed source for {row["object_id"]}')
            rgb = read_image(picture_path)
            features = encoder.run(None, {'image': prepared(rgb).numpy()})
            active_image = picture_path
        if sha256(target) != row['truth_sha256']:
            raise ValueError(f'Changed reference for {row["object_id"]}')
        h, w = rgb.shape[:2]
        with Image.open(target) as mask_image:
            truth = np.asarray(mask_image.convert('L').resize((w, h), Image.Resampling.NEAREST))
        clicks = [(*p, label) for p, label in zip(row['points'], row['labels'], strict=True)]
        if not clicks or clicks[0][2] != 1:
            excluded.append(dict(object_id=row['object_id'], reason='first recorded point is not positive'))
            continue
        infer = click_decoder(decoder, contract, features)
        identity = dict(object_id=row['object_id'], photo_id=row['capture_id'], category=row['category'],
                        group=row['leakage_group'], truth_sha256=row['truth_sha256'],
                        source_sha256=row['source_sha256'])
        for record in audit(truth, clicks, infer):
            records.append(dict(record, **identity))
        for record in simulated_corrections(truth, clicks[0], infer):
            corrected.append(dict(record, **identity))
    grid = []
    editor_inputs = []
    grid_dir = output / 'retouch-grid'
    grid_dir.mkdir()
    grid_controls = {'dust': ('heal', .021), 'crossing_line': ('remove', .09),
                     'fine_edge': ('heal', .035), 'image_edge': ('remove', .15),
                     'large_region': ('remove', .55)}
    for name, rgb, target, clicks in grid_cases():
        features = encoder.run(None, {'image': prepared(rgb).numpy()})
        infer = click_decoder(decoder, contract, features)
        cases = audit(target, clicks, infer)
        source_path, truth_path = grid_dir / f'{name}.png', grid_dir / f'{name}-truth.png'
        Image.fromarray(rgb).save(source_path)
        Image.fromarray(target).save(truth_path)
        kind, brush = grid_controls[name]
        editor_inputs.append(dict(case=name, image=str(source_path.resolve()),
                                  truth=str(truth_path.resolve()), kind=kind, brush=brush, clicks=clicks))
        for record in cases:
            xy, labels = prompts(record['clicks'])
            logits, _, _ = infer(xy, labels)
            mask = mask_candidates(logits, rgb.shape[1], rgb.shape[0])[record['selected']]
            file_name = f'{name}-click-{record["click_count"]}.png'
            Image.fromarray(mask.astype(np.uint8) * 255).save(grid_dir / file_name)
            record.update(mask=file_name, mask_sha256=sha256(grid_dir / file_name))
        grid.append(dict(case=name, image_sha256=sha256(grid_dir / f'{name}.png'),
                         target_sha256=sha256(grid_dir / f'{name}-truth.png'), cases=cases))
    (grid_dir / 'editor-inputs.json').write_text(
        json.dumps(editor_inputs, indent=2) + '\n', encoding='utf-8')
    result = dict(schema_version=1, data_version=2, campaign_id=output.name,
                  measured_at_utc=start.isoformat(), analyzer=Path(__file__).name, analyzer_version=2,
                  protocol='B6 beta click / recorded and simulated corrections', protocol_version=2,
                  model_id=contract['model_id'], model_sha256={role: contract[f'{role}_sha256']
                  for role in ('encoder', 'decoder')}, corpus=args.corpus.name, corpus_sha256=sha256(args.corpus),
                  corpus_count=len(rows), excluded=excluded, ort_version=ort.__version__,
                  records=records, summary=summarize(records), simulated_records=corrected,
                  simulated_summary=summarize(corrected), synthetic_grid=grid,
                  limits=['Development validation only. Confirmed gesture holdout was not opened.',
                          'Simulated corrections use the reference, and are not recorded user gestures.',
                          'IoU on a 1024px-long-edge proxy with uncertain label 128 excluded.',
                          'People overrepresented; scores cannot set a general-purpose threshold alone.'],
                  cpp_fixture=fixture(fixture_dir, args.base, args.heads))
    (output / 'result.json').write_text(json.dumps(result, allow_nan=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result['simulated_summary']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('corpus', 'models', 'model_manifest', 'base', 'heads', 'output'):
        parser.add_argument(name, type=Path)
    run(parser.parse_args())
