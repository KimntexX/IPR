"""Corpus gates: provenance, review, leakage, unknowns and photo completeness."""
from contextlib import contextmanager
import json
from pathlib import Path
import tempfile
import unittest

import numpy as np
from PIL import Image

from click_segmentation import sha256
from segmentation_training_corpus import CorpusStore, make_catalog
from test_segmentation_annotation import payload
from segmentation_annotation import Store
from import_segmentation_references import import_references


@contextmanager
def fixture():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source = root/'source.jpg'; Image.new('RGB', (80, 60), 'orange').save(source)
        catalog = root/'catalog.json'
        catalog.write_text(json.dumps({'cases': [{'id': 'photo-1', 'image': str(source),
            'session': 'day1', 'leakage_group': 'day1', 'camera': 'test', 'split': 'train'}]}))
        reviews = root/'trials';reviews.mkdir()
        review_dir = reviews/('a'*32);review_dir.mkdir()
        mask = np.zeros((6, 8), np.uint8);mask[1:5, 1:7] = 255
        Image.fromarray(mask).save(review_dir/'prediction-analysis.png')
        (review_dir/'review.json').write_text(json.dumps({'source_sha256': sha256(source),
            'prediction_sha256': sha256(review_dir/'prediction-analysis.png'),
            'analysis_size': [8, 6], 'model_sha256': 'fake model',
            'created_utc': '2026-11-16T00:00:00Z', 'target': 'old target'}))
        store = CorpusStore(catalog, root/'corpus', reviews)
        yield root, source, store


def reviewed(source):
    return {**payload(source), 'status': 'reviewed', 'category': 'person',
        'extent': 'whole visible person on the left', 'reviewer': 'test reviewer', 'human_verified': True}


class CorpusTests(unittest.TestCase):
    def test_native_training_seed_requires_explicit_training_opt_in(self):
        with fixture() as (root, _, store):
            case = store.cases['photo-1']
            seed_id = 'a' * 32
            folder = root / 'trials' / seed_id
            array = np.zeros((60, 80), np.uint8)
            array[10:50, 10:70] = 255
            array[10:14, 10:70] = 128
            mask_path = folder / 'prediction-analysis.png'
            Image.fromarray(array).save(mask_path)
            record_path = folder / 'review.json'
            record = json.loads(record_path.read_text())
            record.update(prediction_sha256=sha256(mask_path), analysis_size=[80, 60],
                          ai_preparation={'method': 'ipr_guided_training_native_v001'})
            record_path.write_text(json.dumps(record))

            self.assertEqual(store.proposals_for('photo-1'), [])
            with self.assertRaisesRegex(ValueError, 'lot'):
                store.seed('photo-1', seed_id)
            case['native_training_assistance_allowed'] = True
            self.assertEqual(len(store.proposals_for('photo-1')), 1)
            seed, provenance = store.seed('photo-1', seed_id)
            np.testing.assert_array_equal(np.asarray(seed), array)
            self.assertFalse(provenance['upsampled_not_full_resolution_truth'])
            case['split'] = 'validation'
            self.assertEqual(store.proposals_for('photo-1'), [])
            with self.assertRaisesRegex(ValueError, 'lot'):
                store.seed('photo-1', seed_id)

    def test_visual_native_seed_preserves_unknowns_and_ai_history(self):
        with fixture() as (root, source, store):
            case = store.cases['photo-1']
            case.update(manual_only=True, vision_assistance_allowed=True, split='validation')
            folder = root/'trials'/('b'*32); folder.mkdir()
            array = np.zeros((60, 80), np.uint8)
            array[10:50, 10:70] = 255; array[10:14, 10:70] = 128
            Image.fromarray(array).save(folder/'prediction-analysis.png')
            (folder/'review.json').write_text(json.dumps({'source_sha256': sha256(source),
                'prediction_sha256': sha256(folder/'prediction-analysis.png'), 'analysis_size': [80, 60],
                'model_sha256': None, 'created_utc': '2026-11-20T00:00:00Z',
                'ai_preparation': {'method': 'codex_visual_native_v001', 'candidate_model_used': False}}))
            store.refresh_proposals()
            self.assertEqual(len(store.proposals_for('photo-1')), 1)
            with self.assertRaisesRegex(ValueError, 'SAM'): store.seed('photo-1', 'a'*32)
            seed, _ = store.seed('photo-1', 'b'*32)
            np.testing.assert_array_equal(np.asarray(seed), array)
            row = store.save({**reviewed(source), 'status': 'preannotated_ai', 'seed_id': 'b'*32,
                'entries': [{'kind': 'brush', 'label': 0, 'radius': .02, 'points': [[.5, .5]]}]})
            self.assertFalse(row['human_verified']); self.assertIsNone(row['reviewer'])
            self.assertFalse(row['segmentation_eligible'])
            self.assertTrue(row['ai_assisted_reference'])
            with Image.open(row['truth']) as mask:
                self.assertEqual(mask.getpixel((40, 30)), 0)
                self.assertEqual(mask.getpixel((30, 11)), 128)
            with self.assertRaisesRegex(ValueError, 'Aucun masque'): store.corpus_export()
            # Even removal of the original seed cannot erase the assistance history.
            store.save({**reviewed(source), 'object_id': row['object_id']})
            entry = json.loads(store.corpus_export().read_text(encoding='utf-8'))['objects'][0]
            self.assertTrue(entry['ai_assisted_reference']); self.assertFalse(entry['independent_review'])
            self.assertEqual(entry['ai_preparation']['method'], 'codex_visual_native_v001')
            case['split'] = 'test'
            with self.assertRaisesRegex(ValueError, 'test'): store.seed('photo-1', 'b'*32)
            self.assertEqual(store.proposals_for('photo-1'), [])

    def test_visual_seed_rejects_non_native_or_colored_masks(self):
        with fixture() as (root, _, store):
            folder = root/'trials'/('a'*32)
            record_path = folder/'review.json'
            record = json.loads(record_path.read_text())
            record['ai_preparation'] = {'method': 'codex_visual_native_v001'}
            record_path.write_text(json.dumps(record)); store.refresh_proposals()
            with self.assertRaisesRegex(ValueError, 'native'): store.seed('photo-1', 'a'*32)
            Image.new('RGB', (80, 60), (255, 0, 0)).save(folder/'prediction-analysis.png')
            record.update(analysis_size=[80, 60], prediction_sha256=sha256(folder/'prediction-analysis.png'))
            record_path.write_text(json.dumps(record)); store.refresh_proposals()
            with self.assertRaisesRegex(ValueError, 'gris'): store.seed('photo-1', 'a'*32)

    def test_existing_manual_reference_import_is_exact_draft_and_idempotent(self):
        with fixture() as (root, source, store):
            original = Store(store.catalog_path, root/'manual')
            old = original.save(payload(source));old_hash = sha256(old['truth'])
            import_references(store, original.output)
            row = store.revisions('photo-1')[0]
            self.assertEqual(row['truth_sha256'], old_hash)
            self.assertEqual(row['status'], 'draft')
            self.assertTrue(row['manual_reference']['pixels_reproduced_exactly'])
            with self.assertRaisesRegex(ValueError, 'Aucun masque'): store.corpus_export()
            store.save({**reviewed(source), 'object_id': row['object_id']})
            accepted = store.revisions('photo-1')[0]
            self.assertEqual(accepted['manual_reference'], row['manual_reference'])
            import_references(store, original.output)
            self.assertEqual(store.revisions('photo-1')[0]['revision'], accepted['revision'])
            self.assertEqual(sha256(old['truth']), old_hash)

    def test_corrupted_manual_reference_cannot_be_imported(self):
        with fixture() as (root, source, store):
            original = Store(store.catalog_path, root/'manual')
            old = original.save(payload(source));Path(old['truth']).write_bytes(b'bad')
            with self.assertRaisesRegex(ValueError, 'changé'): import_references(store, original.output)
            self.assertEqual(store.revisions('photo-1'), [])

    def test_draft_and_corrected_never_export_as_truth(self):
        with fixture() as (_, source, store):
            data = reviewed(source)
            row = store.save({**data, 'status': 'draft'})
            self.assertFalse(row['completed']);self.assertFalse(row['segmentation_eligible'])
            with self.assertRaisesRegex(ValueError, 'Aucun masque'): store.corpus_export()
            store.save({**data, 'object_id': row['object_id'], 'status': 'corrected'})
            with self.assertRaisesRegex(ValueError, 'Aucun masque'): store.corpus_export()

    def test_review_requires_extent_identity_and_explicit_confirmation(self):
        with fixture() as (_, source, store):
            for key, value in [('extent', ''), ('reviewer', ''), ('human_verified', False), ('category', 'bad')]:
                with self.subTest(key=key), self.assertRaises(ValueError): store.save({**reviewed(source), key: value})
            self.assertEqual(store.revisions('photo-1'), [])

    def test_reviewed_unknown_category_is_segmentation_only(self):
        with fixture() as (_, source, store):
            row = store.save({**reviewed(source), 'category': 'unclassified'})
            path = store.corpus_export();data = json.loads(path.read_text(encoding='utf-8'))
            self.assertEqual(len(data['objects']), 1)
            self.assertFalse(data['objects'][0]['detection_eligible'])
            self.assertEqual(row['bbox_xyxy_exclusive'], [16, 12, 65, 49])

    def test_model_seed_is_draft_full_size_correctable_and_traced(self):
        with fixture() as (root, source, store):
            seed = root/'trials'/('a'*32)/'prediction-analysis.png';before = sha256(seed)
            data = {**reviewed(source), 'status': 'draft', 'seed_id': 'a'*32,
                'entries': [{'kind': 'brush', 'label': 0, 'radius': .02, 'points': [[.5, .5]]}]}
            row = store.save(data)
            self.assertEqual(row['seed']['seed_analysis_size'], [8, 6])
            self.assertEqual(row['status'], 'draft')
            with Image.open(row['truth']) as mask:
                self.assertEqual(mask.size, (80, 60));self.assertEqual(mask.getpixel((40, 30)), 0)
                self.assertEqual(mask.getpixel((20, 20)), 255)
            self.assertEqual(before, sha256(seed))

    def test_reserved_test_refuses_model_seed(self):
        with fixture() as (_, _, store):
            store.cases['photo-1']['split'] = 'test'
            self.assertEqual(store.proposals_for('photo-1'), [])
            with self.assertRaisesRegex(ValueError, 'test réservé'): store.seed('photo-1', 'a'*32)

    def test_changed_seed_refused(self):
        with fixture() as (root, _, store):
            (root/'trials'/('a'*32)/'prediction-analysis.png').write_bytes(b'bad')
            with self.assertRaisesRegex(ValueError, 'modifiée'): store.seed('photo-1', 'a'*32)

    def test_saved_seed_remains_reproducible_without_external_trial(self):
        with fixture() as (root, source, store):
            row = store.save({**reviewed(source), 'seed_id': 'a'*32})
            retained = store.output/'seed-assets'/('a'*32)/'review.json'
            self.assertEqual(sha256(retained), row['seed']['review_sha256'])
            # Simulate an unavailable removable trial directory without deleting user files.
            detached = root/'unavailable-trials';detached.mkdir()
            reloaded = CorpusStore(store.catalog_path, store.output, detached)
            _, provenance = reloaded.seed('photo-1', 'a'*32)
            self.assertEqual(provenance, row['seed'])

    def test_photo_exhaustiveness_and_subject_snapshot_expire_after_edit(self):
        with fixture() as (_, source, store):
            data = reviewed(source);row = store.save(data)
            store.photo_review('photo-1', {'confirmed': True, 'reviewer': 'test',
                'exhaustive_categories': ['person'], 'main_subject_ids': [row['object_id']]})
            first = json.loads(store.corpus_export().read_text(encoding='utf-8'))
            self.assertTrue(first['objects'][0]['detection_eligible'])
            self.assertEqual(first['photos'][0]['main_subject_ids'], [row['object_id']])
            store.save({**data, 'object_id': row['object_id']})
            second = json.loads(store.corpus_export().read_text(encoding='utf-8'))
            self.assertFalse(second['objects'][0]['detection_eligible'])
            self.assertFalse(second['photos'][0]['photo_review_current'])

    def test_photo_cannot_claim_draft_objects_are_exhaustive(self):
        with fixture() as (_, source, store):
            store.save({**reviewed(source), 'status': 'draft'})
            with self.assertRaisesRegex(ValueError, 'non relu'):
                store.photo_review('photo-1', {'confirmed': True, 'reviewer': 'test',
                    'exhaustive_categories': ['person'], 'main_subject_ids': []})

    def test_verified_absence_exports_negative_photo_without_fake_mask(self):
        with fixture() as (_, _, store):
            store.photo_review('photo-1', {'confirmed': True, 'reviewer': 'test',
                'exhaustive_categories': ['animal'], 'main_subject_ids': []})
            data = json.loads(store.corpus_export().read_text(encoding='utf-8'))
            self.assertEqual(data['objects'], [])
            self.assertEqual(data['photos'][0]['exhaustive_categories'], ['animal'])

    def test_split_group_and_identical_source_leakage_refused(self):
        with fixture() as (root, source, store):
            store.save(reviewed(source))
            store.cases['copy'] = {**store.cases['photo-1'], 'id': 'copy', 'split': 'test', 'leakage_group': 'day2'}
            store.save({**reviewed(source), 'case_id': 'copy'})
            with self.assertRaisesRegex(ValueError, 'plusieurs ensembles'): store.corpus_export()
            data = json.loads(store.catalog_path.read_text())
            data['cases'].append({**data['cases'][0], 'id': 'copy', 'split': 'test'})
            store.catalog_path.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, 'Fuite'): CorpusStore(store.catalog_path, root/'new', store.reviews_path)

    def test_source_or_truth_change_blocks_export(self):
        with fixture() as (_, source, store):
            row = store.save(reviewed(source))
            Path(row['truth']).write_bytes(b'bad')
            with self.assertRaisesRegex(ValueError, 'modifié'): store.corpus_export()

    def test_assignment_cannot_be_changed_after_annotation(self):
        with fixture() as (_, source, store):
            row = store.save(reviewed(source))
            store.cases['photo-1']['split'] = 'validation'
            with self.assertRaisesRegex(ValueError, 'répartition'): store.corpus_export()
            with self.assertRaisesRegex(ValueError, 'répartition'):
                store.save({**reviewed(source), 'object_id': row['object_id']})

    def test_catalog_preserves_test_and_exposed_sessions_in_train(self):
        with fixture() as (root, _, _):
            source = root/'old.json';exposed = root/'exposed.json'
            rows = [{'id': str(i), 'image': 'source.jpg', 'session': group, 'split': split}
                    for i, (group, split) in enumerate([('exposed', 'development'), ('exposed', 'development'), ('new', 'reserve')])]
            source.write_text(json.dumps({'cases': rows}));exposed.write_text(json.dumps({'cases': [{'session': 'exposed'}]}))
            data = make_catalog(source, exposed)
            self.assertEqual([r['split'] for r in data['cases']], ['train', 'train', 'test'])

    def test_coverage_counts_reviewed_masks_not_saves(self):
        with fixture() as (_, source, store):
            row = store.save(reviewed(source))
            store.save({**reviewed(source), 'object_id': row['object_id']})
            counts = store.coverage()['counts']['train']
            self.assertEqual(counts['reviewed_masks'], 1);self.assertEqual(counts['groups'], 1)


if __name__ == '__main__': unittest.main()
