import unittest
from segmentation_event_policy import quarantine_reserved_event
from segmentation_training_corpus import CorpusStore


class EventPolicyTests(unittest.TestCase):
    def test_reserved_event_dominates_dates_without_reassigning_history(self):
        original=[dict(id='a',camera='Canon',leakage_group='Canon|2025-10-05',split='train',role='training_expansion_candidate'),
                  dict(id='b',camera='Canon',leakage_group='Canon|2025-10-11',split='test',role='locked_test'),
                  dict(id='c',camera='Other',leakage_group='Other|2025-10-06',split='validation',role='validation_candidate_pending_review')]
        result=quarantine_reserved_event(original,'Canon','2025-10-05','2025-10-15','trip')
        self.assertEqual(result[0]['role'],'quarantined_reserved_event')
        self.assertEqual(result[0]['split'],'train')
        self.assertEqual(result[1]['role'],'locked_test')
        self.assertEqual(result[2],original[2])
        self.assertEqual(original[0]['role'],'training_expansion_candidate')

    def test_overlay_requires_an_actual_reserved_member(self):
        with self.assertRaises(ValueError):
            quarantine_reserved_event([dict(id='a',camera='Canon',leakage_group='Canon|2025-10-05',split='train')],
                                      'Canon','2025-10-05','2025-10-15','trip')

    def test_manual_validation_cannot_import_teacher_proposals_or_read_missing_source(self):
        store=CorpusStore.__new__(CorpusStore)
        store.cases={'manual':dict(split='validation',manual_only=True,image='must-not-be-opened')}
        self.assertEqual(store.proposals_for('manual'),[])
        with self.assertRaises(ValueError):store.seed('manual','any-teacher-result')
