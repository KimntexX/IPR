"""Metadata-only preparation for SAM adaptation/distillation, without reading test pixels."""
import argparse
from collections import Counter
import datetime
import json
from pathlib import Path

from click_segmentation import sha256, write_json


def classify_candidates(cases, exposed):
    if not cases or not exposed:
        raise ValueError('Catalog and exposure history are required')
    seen = {field: set() for field in ('leakage_group', 'capture_id', 'source_sha256')}
    for row in exposed:
        if row.get('split') not in ('train', 'validation'):
            raise ValueError('Unexpected exposure partition')
        for field in seen:
            if not row.get(field):
                raise ValueError('Incomplete exposure history')
            seen[field].add(row[field])
    owners = {field: {} for field in ('leakage_group', 'capture_id')}
    identifiers = set()
    output = []
    for case in cases:
        if (not case.get('id') or case['id'] in identifiers
                or not case.get('leakage_group') or not case.get('capture_id')
                or case.get('split') not in ('train', 'validation', 'test')):
            raise ValueError('Invalid catalog identity/partition')
        identifiers.add(case['id'])
        for field, assigned in owners.items():
            value = case[field]
            if value in assigned and assigned[value] != case['split']:
                raise ValueError('Catalog group/capture crosses partitions')
            assigned[value] = case['split']
        exposed_before = any(case.get(field) in values for field, values in seen.items())
        if case['split'] == 'test':
            if exposed_before:
                raise ValueError('Reserved test identity was previously exposed')
            role = 'locked_test'
        elif exposed_before:
            role = 'existing_train' if case['split'] == 'train' else 'exposed_development_validation'
        else:
            role = 'training_expansion_candidate' if case['split'] == 'train' else 'validation_candidate_pending_review'
        row = {key: case[key] for key in ('id', 'capture_id', 'leakage_group', 'split')}
        row.update(role=role, camera=case.get('camera', 'unknown'))
        if role != 'locked_test':
            row['image'] = case['image']
        output.append(row)
    return output


def run(catalog, manifest, output):
    catalog, manifest, output = Path(catalog), Path(manifest), Path(output)
    if output.exists():
        raise FileExistsError(output)
    data = json.loads(catalog.read_text(encoding='utf-8'))
    exposure = json.loads(manifest.read_text(encoding='utf-8'))
    candidates = classify_candidates(data['cases'], exposure['objects'])
    result = {
        'schema_version': 1, 'created_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'catalog': str(catalog.resolve()), 'catalog_sha256': sha256(catalog),
        'exposed_manifest': str(manifest.resolve()), 'exposed_manifest_sha256': sha256(manifest),
        'tool_sha256': sha256(__file__), 'candidates': candidates,
        'counts_by_role': dict(Counter(row['role'] for row in candidates)),
        'groups_by_role': {role: sorted({r['leakage_group'] for r in candidates if r['role'] == role})
                           for role in sorted({r['role'] for r in candidates})},
        'training_started': False, 'model_weights_loaded': False,
        'source_image_pixels_opened': False, 'test_pixels_opened': False,
        'source_catalog_changed': False, 'annotations_changed': False,
        'limits': ['Only the known pilot exposure manifest is checked; this does not certify all earlier viewing history',
                   'Session/camera group labels require cross-camera event and near-duplicate review',
                   'A metadata candidate is not a reviewed mask or a statistically sufficient corpus',
                   'Existing train or exposed validation must never be relabeled as an independent test'],
    }
    write_json(output, result)
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('catalog', type=Path)
    parser.add_argument('exposed_manifest', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    print(run(args.catalog, args.exposed_manifest, args.output)['counts_by_role'])
