"""Paired sampler checks: exact replay, coverage, and rejection of validation."""
from optional_dependencies import require
require('torch')
from collections import Counter
from itertools import islice
import unittest
from conv_sampling import batches
from study_conv_duration import batch_indices


class SamplingTests(unittest.TestCase):
    def rows(self):
        return [dict(split='train', capture_id=str(i % 3)) for i in range(7)]

    def test_control_continues_original_stream(self):
        rows = self.rows()
        expected = list(islice(batch_indices(rows, 1729, completed_steps=8192), 30))
        actual = list(islice(batches(rows, 1729, 'photo', photo_offset_steps=8192), 30))
        self.assertEqual(actual, expected)

    def test_mixed_cycles_cover_every_object_and_every_photo(self):
        rows = self.rows()
        pairs = list(islice(batches(rows, 1729, 'mixed_photo_object'), 21))
        self.assertEqual(set(Counter(p[1] for p in pairs).values()), {3})
        self.assertEqual(set(Counter(rows[p[0]]['capture_id'] for p in pairs).values()), {7})

    def test_resume_is_identical(self):
        for mode in ('photo', 'mixed_photo_object'):
            full = list(islice(batches(self.rows(), 2718, mode, photo_offset_steps=8192), 160))
            resumed = list(islice(batches(self.rows(), 2718, mode, 128, 8192), 32))
            self.assertEqual(resumed, full[128:])

    def test_validation_and_unknown_mode_refused(self):
        with self.assertRaises(ValueError):
            next(batches(self.rows(), 1729, 'unknown'))
        for mode in ('photo', 'mixed_photo_object'):
            rows = self.rows()
            rows[0]['split'] = 'validation'
            with self.assertRaises(ValueError):
                next(batches(rows, 1729, mode))
