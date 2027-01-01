import unittest
import numpy as np

from study_click_refinement import evaluate


class RefinementTests(unittest.TestCase):
    def test_score_selection_does_not_use_truth(self):
        truth=np.zeros((12,12),bool);truth[3:8,3:8]=True
        masks=np.stack([np.zeros_like(truth),truth])
        result=evaluate(masks,[.9,.1],truth,np.ones_like(truth))
        self.assertEqual(result['selected_index'],0)
        self.assertEqual(result['selected_metrics']['iou'],0)
        self.assertEqual(result['oracle_best_iou_index'],1)
        self.assertEqual(result['oracle_best_iou'],1)

    def test_single_candidate_has_no_oracle_selection_advantage(self):
        truth=np.ones((4,4),bool)
        result=evaluate(truth[None],[.2],truth,np.ones_like(truth))
        self.assertEqual(result['selected_metrics']['iou'],result['oracle_best_iou'])

    def test_official_float_binary_output_is_accepted(self):
        truth=np.ones((4,4),bool)
        self.assertEqual(evaluate(truth[None].astype(np.float32),[.5],truth,truth)['selected_metrics']['iou'],1)

    def test_invalid_candidates_are_refused(self):
        truth=np.zeros((4,4),bool)
        for masks,scores in [(truth,[.5]),(truth[None],[float('nan')]),(truth[None],[.5,.2]),(np.full((1,4,4),.4),[.2])]:
            with self.assertRaises(ValueError):evaluate(masks,scores,truth,np.ones_like(truth))


if __name__=='__main__':unittest.main()
