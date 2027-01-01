from optional_dependencies import require
require('torch')
import unittest

import numpy as np

from guided_completion_outline import outline_candidates


class CompletionOutlineTests(unittest.TestCase):
    def test_fills_a_notch_along_a_supported_outline(self):
        guide = np.zeros((144,192),bool)
        guide[32:92,24:168] = True
        verified = guide.copy()
        verified[92:112,24:70] = True
        verified[92:112,118:168] = True
        confidence = np.full(guide.shape,.93,np.float32)
        corrected = outline_candidates(guide,verified,confidence)
        self.assertTrue(corrected[105,96])
        self.assertFalse(corrected[127,96])
        self.assertTrue(corrected[verified].all())

    def test_does_not_bridge_a_gap_without_a_supporting_surface(self):
        guide = np.zeros((144,192),bool)
        guide[40:94,24:70] = True
        guide[40:94,118:168] = True
        verified = guide.copy()
        verified[94:102,24:70] = True
        confidence = np.full(guide.shape,.93,np.float32)
        np.testing.assert_array_equal(outline_candidates(guide,verified,confidence),verified)


if __name__ == "__main__":
    unittest.main()
