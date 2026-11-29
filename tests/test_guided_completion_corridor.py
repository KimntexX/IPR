from optional_dependencies import require
require('torch')
import unittest

import numpy as np

from guided_completion_corridor import repair_corridors


class CompletionCorridorTests(unittest.TestCase):
    def example(self, first, second):
        guide = np.zeros((80,110),bool)
        guide[:,20:46] = True
        proposed = guide.copy()
        proposed[:,46:60] = True
        rgb = np.zeros((*guide.shape,3),np.uint8)
        rgb[:,:68] = first
        rgb[:,68:] = second
        return guide,proposed,rgb

    def test_finds_edge_outside_the_proposal_with_all_signals(self):
        guide,proposed,rgb = self.example((190,190,190),(40,40,40))
        for refined in repair_corridors(rgb,guide,proposed).values():
            self.assertTrue(refined[40,67])
            self.assertFalse(refined[40,69])
            self.assertTrue(refined[guide].all())

    def test_gray_drops_an_equal_luma_color_edge(self):
        guide,proposed,rgb = self.example((200,0,0),(0,60,0))
        refined = repair_corridors(rgb,guide,proposed)
        self.assertTrue(refined["rgb"][40,67])
        self.assertTrue(refined["hybrid"][40,67])
        self.assertFalse(refined["gray"][40,67])


if __name__ == "__main__":
    unittest.main()
