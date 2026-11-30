from optional_dependencies import require
require('torch')
import unittest

import numpy as np

from guided_completion_segment_gate import verify_segments


class CompletionSegmentGateTests(unittest.TestCase):
    def test_keeps_connected_supported_strip_and_preserves_guide(self):
        guide = np.zeros((80,100),bool)
        guide[10:71,15:44] = True
        proposed = guide.copy()
        proposed[10:71,44:58] = True
        rgb = np.zeros((*guide.shape,3),np.uint8)
        rgb[proposed] = 200
        result = verify_segments(rgb,guide,proposed)
        self.assertTrue(result[guide].all())
        self.assertTrue(result[40,57])
        self.assertFalse((result & ~proposed).any())

    def test_flat_extension_and_disconnected_patch_are_rejected(self):
        guide = np.zeros((80,100),bool)
        guide[10:71,15:44] = True
        proposed = guide.copy()
        proposed[10:71,44:58] = True
        proposed[15:64,70:86] = True
        rgb = np.full((*guide.shape,3),120,np.uint8)
        rgb[15:64,70:86] = 240
        np.testing.assert_array_equal(verify_segments(rgb,guide,proposed),guide)


if __name__ == "__main__":
    unittest.main()
