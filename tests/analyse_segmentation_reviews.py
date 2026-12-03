"""Read-only analysis of saved interactive masks; never promote predictions to truth."""
import argparse
import datetime
import json
from pathlib import Path
import statistics
import subprocess

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import metrics, read_rgb, sha256, validate_clicks, write_json


def inspect_record(path, case, manifest_sha):
    record = json.loads(path.read_text(encoding='utf-8'))
    if record['manifest_sha256'] != manifest_sha:
        raise ValueError(f'Manifest changed: {path}')
    if sha256(case['image']) != record['source_sha256']:
        raise ValueError(f'Source changed: {path}')
    mask_path = path.parent / 'prediction-analysis.png'
    if sha256(mask_path) != record['prediction_sha256']:
        raise ValueError(f'Prediction changed: {path}')
    with Image.open(mask_path) as image:
        prediction = np.array(image.convert('L'))
    if list(prediction.shape[::-1]) != record['analysis_size'] or not np.isin(prediction, [0, 255]).all():
        raise ValueError(f'Invalid prediction: {path}')
    with Image.open(case['truth']) as image:
        if list(image.size) != record['source_size']:
            raise ValueError(f'Truth dimensions differ: {path}')
        full_truth = np.array(image.convert('L'))
        if not np.isin(full_truth, [0, 128, 255]).all():
            raise ValueError(f'Invalid truth: {path}')
        truth = np.array(image.convert('L').resize(tuple(record['analysis_size']), Image.Resampling.NEAREST))
    points, labels = validate_clicks(record['points'], record['labels'])
    coords = (points * record['analysis_size']).astype(int)
    # A positive click outside the old manual object flags a possible changed intent.
    # It does not prove the predicted mask is wrong, nor authorize a new truth.
    click_truth = [int(truth[y, x]) for x, y in coords]
    compatible = all(value == 255 if label else value == 0 for value, label in zip(click_truth, labels))
    prediction = prediction == 255
    target, valid = truth == 255, truth != 128
    tp = int((prediction & target & valid).sum())
    fp = int((prediction & ~target & valid).sum())
    fn = int((~prediction & target & valid).sum())
    scores = record['scores']
    selected = record['selected_index']
    if type(selected) is not int or not 0 <= selected < len(scores) or not np.isfinite(scores).all():
        raise ValueError(f'Invalid scores or selection: {path}')
    result = {
        'review_id': path.parent.name, 'created_utc': record['created_utc'],
        'object_id': record['object_id'], 'image_name': record['image_name'],
        'target_label_from_catalog_not_confirmation_of_intent': record['target'],
        'record_sha256': sha256(path), 'prediction_sha256': sha256(mask_path),
        'source_sha256': record['source_sha256'], 'truth_sha256': sha256(case['truth']),
        'model_sha256': record['model_sha256'], 'points': record['points'], 'labels': record['labels'],
        'click_truth_labels': click_truth, 'prompts_compatible_with_old_truth': compatible,
        'selected_index': selected, 'selected_score': scores[selected],
        'suggested_index': int(np.argmax(scores)), 'selected_suggested': selected == int(np.argmax(scores)),
        'scores': scores, 'reference_revealed': record['reference_revealed'],
        'analysis_size': record['analysis_size'], 'source_size': record['source_size'],
        'predict_ms': record['predict_ms'], 'preparation': record['preparation'],
        'metrics_against_old_truth_diagnostic_only': {
            **metrics(prediction, target, valid), 'true_positive_pixels': tp,
            'false_positive_pixels': fp, 'false_negative_pixels': fn,
            'precision': tp / (tp + fp) if tp + fp else None,
            'recall': tp / (tp + fn) if tp + fn else None,
            'predicted_fraction': float(prediction.mean()), 'truth_fraction': float(target.mean())},
        'intent_warning': 'Intent is not recorded separately; even compatible prompts can target a subset.'}
    return result, record, prediction, target


def board(case, trials, output):
    rgb, _ = read_rgb(case['image'], 1024)
    width, height = 360, 420
    tiles = []
    for title, image in [('Source', rgb), ('Reference manuelle (objet initial)', rgb.copy())]:
        if title.startswith('Reference'):
            mask = trials[0][3]
            image[mask] = (.5 * image[mask] + .5 * np.array([40, 230, 80])).astype(np.uint8)
        tiles.append((title, Image.fromarray(image), None))
    for index, (result, record, prediction, truth) in enumerate(trials, 1):
        image = rgb.copy()
        for mask, color in [(prediction & truth, [40, 230, 80]),
                            (prediction & ~truth, [0, 200, 255]), (~prediction & truth, [255, 160, 20])]:
            image[mask] = (.5 * image[mask] + .5 * np.array(color)).astype(np.uint8)
        thumb = Image.fromarray(image)
        draw = ImageDraw.Draw(thumb)
        for (x, y), label in zip(record['points'], record['labels']):
            x, y = x * thumb.width, y * thumb.height
            draw.ellipse((x-5, y-5, x+5, y+5), fill='white', outline='black', width=2)
            draw.text((x+6, y-5), '+' if label else '-', fill='white', stroke_width=1, stroke_fill='black')
        score = result['metrics_against_old_truth_diagnostic_only']['iou']
        title = f"{index}: {result['review_id'][:8]} | IoU={score:.3f}"
        detail = f"{len(record['points'])} clic(s) | prop. {record['selected_index']+1} | score {result['selected_score']:.3f}"
        tiles.append((title, thumb, detail))
    canvas = Image.new('RGB', (width*4, height*((len(tiles)+3)//4)+40), '#222831')
    draw = ImageDraw.Draw(canvas)
    draw.text((12, 10), 'Vert=accord / cyan=hors reference / orange=reference absente. Intentions possiblement differentes.', fill='white')
    for i, (title, image, detail) in enumerate(tiles):
        x, y = (i % 4)*width, (i//4)*height+40
        image.thumbnail((width-16, height-65), Image.Resampling.LANCZOS)
        canvas.paste(image, (x+(width-image.width)//2, y+55))
        draw.text((x+8, y+5), title, fill='white')
        if detail: draw.text((x+8, y+25), detail, fill='white')
    canvas.save(output)


def run(manifest_path, review_root, output, boards):
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    cases = {case['id']: dict(case) for case in manifest['cases']}
    for case in cases.values():
        if case['split'] != 'development': raise ValueError('Development only')
        for key in ('image', 'truth'):
            case[key] = str((manifest_path.parent / case[key]).resolve())
    groups = {}
    for path in sorted(review_root.glob('*/review.json')):
        record = json.loads(path.read_text(encoding='utf-8'))
        trial = inspect_record(path, cases[record['object_id']], sha256(manifest_path))
        groups.setdefault(record['object_id'], []).append(trial)
    if not groups: raise ValueError('No saved reviews')
    boards.mkdir(parents=True, exist_ok=True)
    results = []
    for key, trials in groups.items():
        trials.sort(key=lambda trial: trial[0]['created_utc'])
        board(cases[key], trials, boards / (Path(cases[key]['image']).stem+'.png'))
        results.extend(trial[0] for trial in trials)
    data = {'schema_version': 1, 'created_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'campaign': 'b5-interactive-user-reviews', 'split': 'development',
        'git_commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip(),
        'analyser_sha256': sha256(__file__), 'manifest_sha256': sha256(manifest_path),
        'scope': 'Existing saved masks only. No inference, training, threshold selection or reserved data.',
        'limits': ['No independent validation; user-selected trials are correlated.',
                   'Catalog target label persists across clicks; user may choose a different object.',
                   'Metrics against old manual truth are diagnostic; no global quality average.',
                   'Only selected candidate mask is saved; no oracle or alternative-mask comparison.',
                   'Measurements at <=1024 analysis pixels, not original definition.'],
        'counts': {'reviews': len(results), 'photos': len(groups),
            'compatible_prompts': sum(r['prompts_compatible_with_old_truth'] for r in results),
            'reference_revealed': sum(r['reference_revealed'] for r in results),
            'chosen_other_than_suggested': sum(not r['selected_suggested'] for r in results)},
        'predict_call_median_ms': statistics.median(r['predict_ms'] for r in results),
        'trials': results}
    write_json(output, data)
    print(json.dumps({'output': str(output), 'counts': data['counts']}, ensure_ascii=False))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('reviews', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--boards', type=Path, required=True)
    args = parser.parse_args()
    run(args.manifest, args.reviews, args.output, args.boards)
