"""Native reference pixels, unknowns and prompt ordering must remain explicit."""
import unittest
import numpy as np
from study_reviewed_segmentation import native_iou,prompt_sets


class ReviewedDiagnosticTests(unittest.TestCase):
    def test_native_truth_is_not_downsampled_for_iou(self):
        ref=np.zeros((8,8),np.uint8);ref[0,0]=255
        proxy=np.zeros((2,2),bool);proxy[0,0]=True
        result=native_iou(proxy,ref)
        self.assertEqual(result['intersection_pixels'],1);self.assertEqual(result['union_pixels'],16)
        self.assertEqual(result['iou'],1/16)

    def test_unknown_pixels_are_excluded_and_invalid_labels_refused(self):
        ref=np.full((4,4),128,np.uint8);ref[0,0]=255
        self.assertEqual(native_iou(np.ones((2,2),bool),ref)['iou'],1)
        ref[1,1]=42
        with self.assertRaisesRegex(ValueError,'Invalid native reference'):native_iou(np.ones((2,2),bool),ref)

    def test_invalid_prediction_is_refused_and_empty_union_is_explicit(self):
        ref=np.zeros((4,4),np.uint8)
        for invalid in [np.zeros((0,2)),np.zeros((2,2,1)),np.array([[float('nan')]]),np.array([[2]])]:
            with self.subTest(shape=invalid.shape),self.assertRaisesRegex(ValueError,'Invalid prediction'):
                native_iou(invalid,ref)
        self.assertIsNone(native_iou(np.zeros((2,2),bool),ref)['iou'])

    def test_single_prompt_is_first_stored_positive_not_oracle_position(self):
        points=[[.1,.1],[.4,.4],[.6,.6]];labels=[0,1,1]
        arms=prompt_sets(points,labels)
        self.assertEqual(arms[0],('first_positive',[[.4,.4]],[1]))
        self.assertEqual(arms[1],('stored_guides',points,labels))
        with self.assertRaises(ValueError):prompt_sets([[.1,.1]],[0])


if __name__=='__main__':unittest.main()
