from optional_dependencies import require
require('psutil')
import json
from pathlib import Path
import unittest

from analyse_segmentation_reviews import inspect_record
from click_segmentation import sha256
from test_segmentation_review import fixture


class ReviewAnalysisTests(unittest.TestCase):
    def saved(self, service, point, selection):
        prepared = service.prepare('first')
        result = service.predict(prepared['session'], [point], [1], 1)
        return Path(service.save(prepared['session'], result['result_id'], selection)['path'])

    def test_exact_agreement_and_read_only_analysis(self):
        with fixture() as (_, service):
            path = self.saved(service, [.2, .2], 0)
            before = sha256(path)
            truth_before = sha256(service.cases['first']['truth'])
            result, *_ = inspect_record(path, service.cases['first'], sha256(service.manifest))
            self.assertTrue(result['prompts_compatible_with_old_truth'])
            self.assertEqual(result['metrics_against_old_truth_diagnostic_only']['iou'], 1)
            self.assertFalse(result['selected_suggested'])
            self.assertEqual(sha256(path), before)
            self.assertEqual(sha256(service.cases['first']['truth']), truth_before)

    def test_different_object_flagged_not_called_a_failure(self):
        with fixture() as (_, service):
            path = self.saved(service, [.8, .2], 1)
            result, *_ = inspect_record(path, service.cases['first'], sha256(service.manifest))
            self.assertFalse(result['prompts_compatible_with_old_truth'])
            self.assertEqual(result['metrics_against_old_truth_diagnostic_only']['iou'], 0)
            self.assertIn('Intent is not recorded', result['intent_warning'])

    def test_changed_mask_or_manifest_rejected(self):
        with fixture() as (_, service):
            path = self.saved(service, [.2, .2], 0)
            with self.assertRaisesRegex(ValueError, 'Manifest changed'):
                inspect_record(path, service.cases['first'], 'wrong')
            (path.parent / 'prediction-analysis.png').write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'Prediction changed'):
                inspect_record(path, service.cases['first'], sha256(service.manifest))

    def test_changed_source_rejected(self):
        with fixture() as (root, service):
            path = self.saved(service, [.2, .2], 0)
            (root / 'source.png').write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'Source changed'):
                inspect_record(path, service.cases['first'], sha256(service.manifest))


if __name__ == '__main__':
    unittest.main()
