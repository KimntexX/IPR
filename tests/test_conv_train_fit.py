"""Isolation of the training-only conditioning diagnostic."""
from optional_dependencies import require
require('torch')
import unittest
from study_conv_train_fit import select_train_pair


class TrainPairTests(unittest.TestCase):
    def rows(self):
        return [dict(object_id=key, split='train', capture_id='capture',
                     case_id='case', source_sha256='same') for key in ('a', 'b')]

    def test_identical_photo_with_two_distinct_targets(self):
        rows = self.rows()
        self.assertEqual(select_train_pair(rows, ['a', 'b']), rows)

    def test_validation_and_test_are_refused(self):
        for split in ('validation', 'val', 'test'):
            rows = self.rows()
            rows[1]['split'] = split
            with self.assertRaises(ValueError):
                select_train_pair(rows, ['a', 'b'])

    def test_duplicate_and_different_photos_are_refused(self):
        with self.assertRaises(ValueError):
            select_train_pair(self.rows(), ['a', 'a'])
        for field in ('capture_id', 'case_id', 'source_sha256'):
            rows = self.rows()
            rows[1][field] = 'different'
            with self.assertRaises(ValueError):
                select_train_pair(rows, ['a', 'b'])
