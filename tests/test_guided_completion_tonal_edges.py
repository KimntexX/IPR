from optional_dependencies import require
require('torch')
import unittest
from unittest.mock import patch

import numpy as np

from guided_completion_tonal_edges import agreement_in_shadows, run_tonal_edges


class CompletionTonalEdgeTests(unittest.TestCase):
    def test_accepts_alternate_agreement_only_in_shadows(self):
        neutral = np.array([[False,True,False,False]])
        exposure = np.array([[True,False,True,True]])
        shadows = np.array([[True,False,False,True]])
        luma = np.array([[.05,.03,.06,.23]])
        expected = np.array([[True,False,False,False]])
        np.testing.assert_array_equal(agreement_in_shadows(neutral,exposure,shadows,luma),expected)

    def test_proposal_uses_only_neutral_and_membership_is_shared(self):
        guide = np.zeros((40,48),bool)
        guide[5:35,5:25] = True
        neutral = np.full((*guide.shape,3),55,np.uint8)
        linear = np.full(neutral.shape,.04,np.float32)
        score = np.full(guide.shape,.95,np.float32)
        model = object()
        with (patch("guided_completion_tonal_edges.probabilities",return_value=score) as proposer,
              patch("guided_completion_tonal_edges.native_refine",side_effect=lambda _p,_rgb,g:g) as refiner,
              patch("guided_completion_tonal_edges.compare_regions",return_value=(np.zeros_like(guide),None,None)) as membership):
            views = list(run_tonal_edges(model,linear,neutral,guide,None,"cpu",.8,lambda:None))
        self.assertEqual(proposer.call_count,1)
        self.assertIs(proposer.call_args.args[1],neutral)
        self.assertEqual(refiner.call_count,3)
        self.assertEqual(membership.call_count,1)
        self.assertIs(membership.call_args.args[0],neutral)
        self.assertTrue(all(np.all(mask[guide]) for _,_,_,mask in views))


if __name__=="__main__":
    unittest.main()
