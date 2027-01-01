from optional_dependencies import require
require('torch')
import unittest

import numpy as np

from guided_completion_continuity import bridge_intervals, verify_continuity


class CompletionContinuityTests(unittest.TestCase):
    def test_weak_interval_needs_two_compatible_anchors_and_a_finite_span(self):
        track = np.column_stack((np.arange(36),np.full(36,30),np.full(36,15)))
        strong = np.zeros(36,bool)
        strong[1:6] = strong[22:27] = True
        color = np.zeros((36,2,3))
        self.assertTrue(bridge_intervals(track,strong,color,24)[14])
        self.assertFalse(bridge_intervals(track,strong,color,8)[14])
        self.assertFalse(bridge_intervals(track,strong,color,24)[32])
        color[6:22,0,0] = .7
        self.assertFalse(bridge_intervals(track,strong,color,24)[14])

    def test_preserves_shadow_edge_with_matching_sides(self):
        guide = np.zeros((112,100),bool)
        guide[:,15:40] = True
        proposed = guide.copy()
        proposed[:,40:59] = True
        rgb = np.full((*guide.shape,3),28,np.uint8)
        rgb[proposed] = 135
        region = rgb[30:82]
        region[proposed[30:82]] = 30
        result = verify_continuity(rgb,guide,proposed,max_gap=64)
        self.assertTrue(result[55,58])
        self.assertTrue(result[guide].all())
        self.assertFalse((result & ~proposed).any())


if __name__ == "__main__":
    unittest.main()
