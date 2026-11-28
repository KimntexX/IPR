"""Duration experiment: deterministic resume and photo-balanced exposure."""
from optional_dependencies import require
require('torch')
from collections import Counter
from itertools import islice
import tempfile
import unittest

from conv_fit_checkpoints import latest_slot, save_slot
from study_conv_duration import batch_indices, summarize


class DurationTests(unittest.TestCase):
    def rows(self):
        return [dict(object_id=str(i), split='train', capture_id=str(i % 3)) for i in range(7)]

    def test_resume_replays_exact_batch_sequence(self):
        rows = self.rows()
        full = list(islice(batch_indices(rows, 1729), 160))
        resumed = list(islice(batch_indices(rows, 1729, completed_steps=128), 32))
        self.assertEqual(resumed, full[128:])
        counts = Counter(rows[i]['capture_id'] for pair in full[:150] for i in pair)
        self.assertEqual(set(counts.values()), {100})

    def test_validation_cannot_enter_sampler(self):
        rows = self.rows()
        rows[0]['split'] = 'validation'
        with self.assertRaises(ValueError):
            next(batch_indices(rows, 1729))

    def test_photo_average_does_not_overweight_many_objects(self):
        records = [dict(capture_id='a', iou=1., clicks_respected=True),
                   dict(capture_id='a', iou=1., clicks_respected=True),
                   dict(capture_id='b', iou=0., clicks_respected=False)]
        result = summarize(records)
        self.assertEqual(result['mean_photo_iou'], .5)
        self.assertAlmostEqual(result['mean_object_iou'], 2/3)
        self.assertFalse(result['all_given_clicks_respected'])

    def test_long_checkpoint_requires_explicit_matching_budget(self):
        with tempfile.TemporaryDirectory() as directory:
            save_slot(directory, 'resume-a.pt', dict(plan_sha256='p', code_sha256={},
                model_id='current', completed_steps=8192))
            with self.assertRaises(ValueError):
                latest_slot(directory, 'p', {}, 'current')
            _, state, _ = latest_slot(directory, 'p', {}, 'current', max_steps=8192)
            self.assertEqual(state['completed_steps'], 8192)
            with self.assertRaises(ValueError):
                latest_slot(directory, 'p', {}, 'current', max_steps=40961)
