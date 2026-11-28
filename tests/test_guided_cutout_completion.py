from optional_dependencies import require
require('torch')
import unittest

import numpy as np
import torch

from guided_cutout_completion import complete, completion_loss, cut


class GuidedCompletionTests(unittest.TestCase):
    def test_recovers_connected_pixels_beyond_the_local_band_and_preserves_the_guide(self):
        guide = np.zeros((44,160), bool)
        guide[19:25, 5:25] = True
        score = np.zeros(guide.shape, np.float32)
        score[19:25, 25:70] = 1.
        score[4:8, 40:55] = 1.
        prediction = complete(score, guide, 0.8)
        self.assertTrue(np.all(prediction[guide]))
        self.assertTrue(prediction[21,68])
        self.assertFalse(prediction[6,50])

    def test_loss_only_supervises_known_reachable_pixels_outside_guide(self):
        logits = torch.zeros(1,1,1,5, requires_grad=True)
        target = torch.tensor([[[[255,128,255,0,255]]]])
        guide = torch.tensor([[[[False, False, True, False, False]]]])
        valid = torch.tensor([[[[True, True, True, True, False]]]])
        completion_loss(logits,target,guide,valid).backward()
        gradient = logits.grad.flatten()
        self.assertLess(gradient[0],0)
        self.assertGreater(gradient[3],0)
        self.assertTrue((gradient[[1,2,4]] == 0).all())

    def test_cut_creates_only_omissions(self):
        original = np.zeros((90,90),bool)
        original[10:70,20:70] = True
        guide = cut(original,(45,20),30,1,0)
        self.assertFalse((guide & ~original).any())
        self.assertGreater((original & ~guide).sum(),1000)


if __name__ == "__main__":
    unittest.main()
