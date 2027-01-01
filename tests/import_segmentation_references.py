"""Copy existing manual references as corpus drafts, preserving source files."""
import argparse
import datetime
import json
from pathlib import Path

import numpy as np
from PIL import Image

from click_segmentation import sha256, write_json
from segmentation_annotation import rasterize
from segmentation_training_corpus import CorpusStore


def import_references(store, source_root):
    source_root = source_root.resolve()
    originals = {}
    for path in source_root.glob('catalog-*.json'):
        for case in json.loads(path.read_text(encoding='utf-8'))['cases']:
            image = (path.parent / case['image']).resolve()
            if case['id'] in originals and originals[case['id']] != image:
                raise ValueError('Source ambiguë entre catalogues manuels')
            originals[case['id']] = image
    by_image = {Path(case['image']).resolve(): case for case in store.cases.values()}
    latest = {}
    for path in source_root.glob('*/annotation.json'):
        row = json.loads(path.read_text(encoding='utf-8'))
        key = row['object_id']
        if key not in latest or latest[key][1]['revision'] < row['revision']: latest[key] = (path, row)
    imported = []
    for key, (path, row) in latest.items():
        if not row['completed']: continue
        if not row.get('origin', '').startswith('manual'): raise ValueError('La source n’est pas une référence manuelle')
        case = by_image.get(originals.get(row['case_id']))
        if case is None: raise ValueError('La photo manuelle manque dans le nouveau catalogue')
        if any(r['object_id'] == key for r in store.revisions(case['id'])):
            imported.append({'object_id': key, 'skipped': 'Already present; left unchanged'})
            continue
        source = case['image'];truth = path.parent/'mask.png'
        if sha256(source) != row['source_sha256'] or sha256(truth) != row['truth_sha256']:
            raise ValueError('Une source ou référence manuelle a changé')
        recreated, _, _ = rasterize(store.source_size(case), row['entries'])
        with Image.open(truth) as expected:
            if not np.array_equal(np.array(expected), np.array(recreated)):
                raise ValueError('Le rejeu des gestes diffère de la référence : import arrêté')
        reference = {'annotation_sha256': sha256(path), 'truth_sha256': row['truth_sha256'],
            'original_object_id': key, 'original_revision': row['revision'], 'pixels_reproduced_exactly': True}
        result = store.save({'case_id': case['id'], 'object_id': key, 'source_sha256': row['source_sha256'],
            'name': row['name'], 'difficulty': row['difficulty'], 'entries': row['entries'],
            'category': 'unclassified', 'extent': '', 'status': 'draft', '_manual_import': reference})
        imported.append({'object_id': key, 'source_sha256': row['source_sha256'], 'case_id': case['id'],
            'manual_reference': reference, 'new_truth_sha256': result['truth_sha256'], 'new_status': result['status']})
    if not imported: raise ValueError('Aucune référence manuelle terminée trouvée')
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    output = store.output/f'manual-import-v001-{stamp}.json'
    write_json(output, {'schema_version': 1, 'created_utc': stamp, 'tool_sha256': sha256(__file__),
        'policy': 'Copy drafts only, no automatic human review, existing objects never overwritten', 'records': imported})
    return output


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('catalog', type=Path);parser.add_argument('output', type=Path)
    parser.add_argument('manual_references', type=Path);parser.add_argument('--reviews', type=Path, required=True)
    args = parser.parse_args()
    store = CorpusStore(args.catalog, args.output, args.reviews)
    print(import_references(store, args.manual_references))
