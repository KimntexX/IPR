"""Freeze a proposed corpus split from the existing B5 annotation catalog."""
import argparse
from collections import Counter
from pathlib import Path
import json

from click_segmentation import write_json
from segmentation_training_corpus import make_catalog


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('catalog', type=Path)
    parser.add_argument('exposed_manifest', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--assistant-catalog', type=Path)
    args = parser.parse_args()
    data = make_catalog(args.catalog, args.exposed_manifest)
    outputs = [args.output] + ([args.assistant_catalog] if args.assistant_catalog else [])
    if len({p.resolve() for p in outputs}) != len(outputs) or any(p.exists() for p in outputs):
        raise ValueError('Choisir des chemins de sortie distincts et nouveaux')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    write_json(args.output, data)
    if args.assistant_catalog:
        args.assistant_catalog.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.assistant_catalog, {'schema_version': 1,
            'policy': 'Assistance for annotation only; no final test images',
            'cases': [{**c, 'diagnostic_target': 'Zone à désigner, intention à décrire dans le corpus'}
                      for c in data['cases'] if c['split'] != 'test']})
    print(json.dumps({'path': str(args.output), 'photos': dict(Counter(c['split'] for c in data['cases'])),
        'groups': dict(Counter(data['groups'].values())),
        'warning': 'Proposed split: review session/near-duplicate groups before any training.'}, ensure_ascii=False))
