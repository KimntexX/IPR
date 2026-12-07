from optional_dependencies import require
require('psutil')
import unittest
import numpy as np
from audit_transfer_validation import accessible_cases,signatures,potential_pairs


class TransferAuditTests(unittest.TestCase):
    def test_reserved_entries_are_excluded_even_with_a_path(self):
        rows=accessible_cases({'candidates':[{'role':'locked_test','image':'never-read'},
                                           {'role':'quarantined_reserved_event','image':'also-never-read'},
                                           {'role':'existing_train','image':'train'}]})
        self.assertEqual(rows,[{'role':'existing_train','image':'train'}])

    def test_signature_identity_flags_a_cross_group_candidate(self):
        image=np.arange(8*9*3,dtype=np.uint8).reshape(8,9,3)
        sig=signatures(image)
        a=dict(sig,id='a',image='a',source_sha256='same',capture_id='a',leakage_group='train',role='existing_train')
        b=dict(sig,id='b',image='b',source_sha256='same',capture_id='b',leakage_group='new',role='validation_candidate_pending_review')
        pairs=potential_pairs([a,b])
        self.assertEqual(len(pairs),1)
        self.assertEqual(pairs[0]['priority'],'blocking_identity')
        self.assertEqual(pairs[0]['dhash64_distance'],0)

    def test_same_group_resemblance_is_not_a_new_partition_conflict(self):
        sig=signatures(np.zeros((8,9,3),np.uint8))
        rows=[dict(sig,id=str(i),image=str(i),source_sha256=str(i),capture_id=str(i),leakage_group='same',role='validation_candidate_pending_review') for i in range(2)]
        self.assertEqual(potential_pairs(rows)[0]['priority'],'within_group_similarity')
