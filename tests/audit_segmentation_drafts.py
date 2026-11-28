"""Build private source/mask pairs; never infer semantic approval from metrics."""
import argparse
from collections import deque
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import sha256, write_json


def component_areas(mask):
    """Four-connected areas on a bounded diagnostic thumbnail, not instances."""
    todo = mask.copy(); areas = []
    while todo.any():
        index = int(np.flatnonzero(todo)[0]); y, x = divmod(index, todo.shape[1])
        queue = deque([(y, x)]);todo[y, x] = False;area = 0
        while queue:
            y, x = queue.popleft();area += 1
            for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                yy, xx = y+dy, x+dx
                if 0 <= yy < todo.shape[0] and 0 <= xx < todo.shape[1] and todo[yy, xx]:
                    todo[yy, xx] = False;queue.append((yy, xx))
        areas.append(area)
    return sorted(areas, reverse=True)


def run(catalog, annotations, output, scene=None):
    output.mkdir(parents=True, exist_ok=True)
    cases = {c['id']: c for c in json.loads(catalog.read_text(encoding='utf-8'))['cases']}
    latest = {}
    for path in annotations.glob('*/annotation.json'):
        row = json.loads(path.read_text(encoding='utf-8'));key = row['object_id']
        if key not in latest or row['revision'] > latest[key]['revision']:
            latest[key] = row | {'annotation_path': str(path)}
    rows = sorted((r for r in latest.values() if r['case_id'].startswith('requested-')
                   and (scene is None or Path(cases[r['case_id']]['image']).stem==scene)),
                  key=lambda r: (r['case_id'], r['category'], r['name']))
    source = None;previous = None;items = [];tiles = []
    for number, row in enumerate(rows, 1):
        case = cases[row['case_id']]
        if previous != case['image']:
            with Image.open(case['image']) as image: source = image.convert('RGB')
            previous = case['image']
        if sha256(row['truth']) != row['truth_sha256']:raise ValueError('Mask fingerprint changed')
        with Image.open(row['truth']) as image: mask = image.convert('L')
        if mask.size != source.size:raise ValueError('Source/mask size mismatch')
        bbox = row['bbox_xyxy_exclusive'];w, h = source.size
        if row['category'] in {'climbing_wall','sky','sea','mat','unclassified'}:
            crop = (0, 0, w, h)
        else:
            margin = max(48, int(max(bbox[2]-bbox[0], bbox[3]-bbox[1])*.18))
            crop = (max(0, bbox[0]-margin), max(0, bbox[1]-margin),
                    min(w, bbox[2]+margin), min(h, bbox[3]+margin))
        plain = source.crop(crop);plain.thumbnail((258, 270), Image.Resampling.LANCZOS)
        m = np.array(mask.crop(crop).resize(plain.size, Image.Resampling.NEAREST)) == 255
        colored = np.array(plain);colored[m] = (colored[m]*.45+np.array([0,235,255])*.55).astype(np.uint8)
        tile = Image.new('RGB', (540, 315), '#222831');draw = ImageDraw.Draw(tile)
        scene = Path(case['image']).stem
        draw.text((5, 2), f'{number:03d} {scene} {row["name"][:37]}', fill='white')
        draw.text((5, 19), row['category']+' / '+row['seed']['ai_preparation']['method'], fill='#bfcbd8')
        tile.paste(plain, (4, 42));tile.paste(Image.fromarray(colored), (276, 42));tiles.append(tile)
        components = None
        if row['category'] == 'climbing_hold':
            small = mask.crop(crop);small.thumbnail((256, 256), Image.Resampling.NEAREST)
            components = component_areas(np.array(small) == 255)
        items.append({'audit_id': number, 'scene': scene, 'object_id': row['object_id'],
                      'revision': row['revision'], 'name': row['name'], 'category': row['category'],
                      'method': row['seed']['ai_preparation']['method'],
                      'annotation_sha256': sha256(row['annotation_path']),
                      'mask_sha256': row['truth_sha256'], 'crop_source_xyxy': crop,
                      'component_areas_diagnostic': components, 'visual_review': None,
                      'human_verified': False})
    for first in range(0, len(tiles), 9):
        board = Image.new('RGB', (1620, 945), '#101820')
        for index, tile in enumerate(tiles[first:first+9]):
            board.paste(tile, ((index % 3)*540, (index // 3)*315))
        board.save(output/f'audit-{first//9+1:02d}.png')
    write_json(output/'inventory.json', {'schema_version': 1, 'catalog_sha256': sha256(catalog),
        'policy': 'Inspection pairs only; topology is not a semantic verdict. No user annotation changed.',
        'objects': items})
    print('Audit atlas:', len(items), 'objects,', (len(items)+8)//9, 'pages', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('catalog', type=Path);parser.add_argument('annotations', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scene')
    args = parser.parse_args();run(args.catalog, args.annotations, args.output,args.scene)
