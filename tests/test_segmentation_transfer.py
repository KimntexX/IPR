import unittest
from prepare_segmentation_transfer import classify_candidates


class TransferPartitionTests(unittest.TestCase):
    def exposure(self):
        return [dict(split='train', leakage_group='old-train', capture_id='old', source_sha256='sha')]

    def case(self, key, split, group, capture=None):
        return dict(id=key, split=split, leakage_group=group, capture_id=capture or key,
                    image='must-not-be-opened.jpg')

    def test_old_train_is_not_presented_as_fresh_validation(self):
        result = classify_candidates([self.case('new-render', 'validation', 'old-train')], self.exposure())
        self.assertEqual(result[0]['role'], 'exposed_development_validation')
        self.assertEqual(result[0]['split'], 'validation')

    def test_test_is_redacted_and_never_opened(self):
        row = classify_candidates([self.case('reserved', 'test', 'reserved-group')], self.exposure())[0]
        self.assertEqual(row['role'], 'locked_test')
        self.assertNotIn('image', row)

    def test_exposed_capture_cannot_be_hidden_in_new_test_group(self):
        with self.assertRaises(ValueError):
            classify_candidates([self.case('duplicate', 'test', 'new-group', 'old')], self.exposure())

    def test_group_partition_conflict_and_duplicate_id_are_refused(self):
        for cases in ([self.case('a','train','g'), self.case('b','validation','g')],
                      [self.case('a','train','g'), self.case('a','train','g')]):
            with self.assertRaises(ValueError):
                classify_candidates(cases, self.exposure())

    def test_unexposed_candidates_keep_existing_partitions(self):
        rows = classify_candidates([self.case('a','train','new-a'),
                                    self.case('b','validation','new-b')], self.exposure())
        self.assertEqual([r['role'] for r in rows],
                         ['training_expansion_candidate', 'validation_candidate_pending_review'])
