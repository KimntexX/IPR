"""Capture/session independence is required, regardless of the number of object masks."""
import unittest
from segmentation_learning_preflight import audit_partition


def row(i,split='train',group='session-1',capture='photo-1',digest='source-1'):
    return {'object_id':str(i),'source_sha256':digest,'capture_id':capture,'leakage_group':group,
            'split':split,'reviewer':'human','category':'climbing_hold','camera':'test camera'}


class LearningGateTests(unittest.TestCase):
    def test_many_objects_on_one_photo_do_not_pass(self):
        result=audit_partition([row(i) for i in range(100)])
        self.assertFalse(result['can_run_exploratory_training'])
        self.assertEqual(result['by_split']['train']['captures'],1)
        self.assertEqual(result['by_split']['train']['objects'],100)
        self.assertEqual(len(result['blocking_reasons']),2)

    def test_independent_train_and_validation_groups_pass_only_engineering_gate(self):
        data=[row(1),row(2,group='session-2',capture='photo-2',digest='source-2'),
              row(3,'validation','session-3','photo-3','source-3')]
        result=audit_partition(data)
        self.assertTrue(result['can_run_exploratory_training'])
        self.assertFalse(result['generalization_qualified']);self.assertFalse(result['reserve_pixels_opened'])

    def test_copies_capture_variants_and_shared_sessions_cannot_leak(self):
        for second in [row(2,'validation','session-2','photo-2','source-1'),
                       row(2,'validation','session-2','photo-1','other-render'),
                       row(2,'validation','session-1','photo-2','source-2')]:
            with self.subTest(second=second),self.assertRaisesRegex(ValueError,'crosses partitions'):
                audit_partition([row(1),second])

    def test_final_test_does_not_replace_missing_validation(self):
        result=audit_partition([row(1),row(2,'test','session-2','photo-2','source-2')])
        self.assertFalse(result['can_run_exploratory_training'])
        self.assertEqual(result['by_split']['validation']['groups'],0)
        self.assertFalse(result['final_test_used_for_learning'])

    def test_invalid_or_unreviewed_metadata_refused(self):
        for data in [[],[row(1),row(1)],[{**row(1),'reviewer':''}],[{**row(1),'split':'unknown'}]]:
            with self.subTest(data=data),self.assertRaises(ValueError):audit_partition(data)


if __name__=='__main__':unittest.main()
