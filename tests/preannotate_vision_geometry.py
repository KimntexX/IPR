"""Rasterize explicitly vision-authored geometry, without a segmentation model.

The source pixels stay local and unchanged. Outputs are AI drafts, never truth.
"""
import argparse
import datetime
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import read_rgb, sha256, write_json
from segmentation_training_corpus import CorpusStore


METHOD = 'codex_visual_native_v001'


def polygon_mask(size, polygons, holes=(), uncertainty=12):
    mask = Image.new('L', size)
    draw = ImageDraw.Draw(mask)
    def pixels(points):
        return [(round(x*(size[0]-1)), round(y*(size[1]-1))) for x, y in points]
    for shapes, label in ((polygons, 255), (holes, 0)):
        for shape in shapes:
            if len(shape) < 3 or not all(0 <= x <= 1 and 0 <= y <= 1 for x, y in shape):
                raise ValueError('Invalid normalized polygon')
            draw.polygon(pixels(shape), fill=label)
    for shape in [*polygons, *holes]:
        points = pixels(shape)
        for a, b in zip(points, points[1:]+points[:1]):
            # The edge of the photograph is a crop, not an uncertain object edge.
            if a[0] == b[0] and a[0] in (0, size[0]-1): continue
            if a[1] == b[1] and a[1] in (0, size[1]-1): continue
            draw.line([a, b], fill=128, width=uncertainty)
    return np.asarray(mask).copy()


def make_mask(spec, rgb, prior):
    size = (rgb.shape[1], rgb.shape[0])
    if spec.get('complement'):
        result = prior[spec['complement']].copy()
        result = np.where(result == 128, 128, 255-result).astype(np.uint8)
    else:
        result = polygon_mask(size, spec['polygons'], spec.get('holes', []), spec.get('uncertainty_px', 14))
        if 'dark_threshold' in spec:
            low, high = spec['dark_threshold']
            maximum = rgb.max(axis=2)
            selected = result != 0
            result[selected & (maximum > low)] = 128
            result[selected & (maximum >= high)] = 0
    for name in spec.get('subtract', []):
        exclusion = prior[name]
        result[exclusion == 255] = 0
        result[(exclusion == 128) & (result != 0)] = 128
    if not np.any(result == 255): raise ValueError('Empty foreground: '+spec['key'])
    return result


def foreground_click(mask, anchor):
    x = min(mask.shape[1]-1, round(anchor[0]*mask.shape[1]))
    y = min(mask.shape[0]-1, round(anchor[1]*mask.shape[0]))
    if mask[y, x] != 255:
        yy, xx = np.where(mask == 255)
        index = np.argmin((xx.astype(np.float64)-x)**2+(yy.astype(np.float64)-y)**2)
        x, y = int(xx[index]), int(yy[index])
    return [x/mask.shape[1], y/mask.shape[0]]


def prepare(guide_path, catalog_path, drafts, output, reviews, do_import=False):
    guide = json.loads(guide_path.read_text(encoding='utf-8'))
    catalog = json.loads(catalog_path.read_text(encoding='utf-8'))
    cases = {c['id']: c for c in catalog['cases']}
    if any(c['split'] != 'validation' or not c.get('vision_assistance_allowed') for c in cases.values()):
        raise ValueError('Explicitly assisted validation catalog required; no reserved test')
    drafts.mkdir(parents=True, exist_ok=False)
    store = CorpusStore(catalog_path, output, reviews) if do_import else None
    records = []
    for photo in guide['photos']:
        case = cases[photo['case_id']]
        if sha256(case['image']) != photo['source_sha256']: raise ValueError('Source changed')
        rgb, identity = read_rgb(case['image'], max_side=100000)
        prior = {}
        for spec in photo['objects']:
            mask = make_mask(spec, rgb, prior)
            prior[spec['key']] = mask
            token = hashlib.sha256((sha256(guide_path)+'|'+case['id']+'|'+spec['key']).encode()).hexdigest()[:32]
            folder = drafts/token; folder.mkdir()
            image_path = folder/'prediction-analysis.png'; Image.fromarray(mask).save(image_path)
            click = foreground_click(mask, spec['anchor'])
            preparation = {'method': METHOD, 'model_identity': 'Codex vision; exact runtime model version unavailable',
                'candidate_model_used': False, 'image_generation_used': False, 'is_human_reference': False,
                'guide_sha256': sha256(guide_path), 'tool_sha256': sha256(__file__),
                'geometry': spec, 'source_read': identity, 'proxy_sha256': photo['proxy_sha256'],
                'limitation': 'Contours drawn from a 1100-pixel visual proxy; native raster is not native contour precision.'}
            record = {'created_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
                'source_sha256': photo['source_sha256'], 'prediction_sha256': sha256(image_path),
                'analysis_size': list(image_path_size(mask)), 'model_sha256': None,
                'target': spec['name'], 'ai_preparation': preparation}
            write_json(folder/'review.json', record)
            # Preview is derived only; the native mask above is the editable draft.
            preview = Image.fromarray(rgb); preview.thumbnail((1100, 1100))
            reduced = np.asarray(Image.fromarray(mask).resize(preview.size, Image.Resampling.NEAREST))
            overlay = np.asarray(preview).copy().astype(np.float32)
            for label, color in ((255, [0, 210, 235]), (128, [245, 164, 54])):
                selected = reduced == label
                overlay[selected] = .55*overlay[selected]+.45*np.array(color)
            Image.fromarray(overlay.astype(np.uint8)).save(folder/'overlay.jpg', quality=90)
            saved = None
            if store:
                existing = [r for r in store.revisions(case['id']) if r['object_id'] == token]
                if existing: raise ValueError('Object already exists; never overwrite a human revision')
                store.proposals[token] = (folder/'review.json', record)
                saved = store.save({'case_id': case['id'], 'source_sha256': photo['source_sha256'],
                    'object_id': token, 'seed_id': token, 'name': spec['name'], 'category': spec['category'],
                    'extent': spec['extent'], 'status': 'preannotated_ai', 'human_verified': False,
                    'reviewer': '', 'entries': [{'kind': 'click', 'label': 1, 'points': [click]}]})
            records.append({'case_id': case['id'], 'key': spec['key'], 'id': token,
                'native_mask': str(image_path.resolve()), 'mask_sha256': record['prediction_sha256'],
                'overlay': str((folder/'overlay.jpg').resolve()), 'click': click,
                'foreground_pixels': int(np.count_nonzero(mask == 255)),
                'uncertain_pixels': int(np.count_nonzero(mask == 128)), 'saved': saved})
        del rgb, prior
    result = {'schema_version': 1, 'method': METHOD, 'guide_sha256': sha256(guide_path),
        'catalog_sha256': sha256(catalog_path), 'human_verified': False, 'records': records,
        'omissions': guide.get('omissions', [])}
    write_json(drafts/'result.json', result)
    return result


def image_path_size(mask):
    return mask.shape[1], mask.shape[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('guide', 'catalog', 'drafts', 'output', 'reviews'):
        parser.add_argument('--'+flag, type=Path, required=True)
    parser.add_argument('--import-drafts', action='store_true')
    args = parser.parse_args()
    result = prepare(args.guide, args.catalog, args.drafts, args.output, args.reviews, args.import_drafts)
    print(json.dumps({'drafts': len(result['records']), 'imported': args.import_drafts}))


if __name__ == '__main__': main()
