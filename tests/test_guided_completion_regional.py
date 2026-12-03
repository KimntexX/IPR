from optional_dependencies import require
require('torch')
import unittest

import numpy as np

from guided_completion_regional import recover_weak_extension, verify_regional


class CompletionRegionalTests(unittest.TestCase):
    def test_preserves_a_shadow_on_subject_and_rejects_clear_background(self):
        guide = np.zeros((224,232),bool)
        guide[58:174,24:95] = True
        proposed = guide.copy()
        proposed[58:174,95:158] = True
        rgb = np.empty((*guide.shape,3),np.uint8)
        rgb[:] = (66,124,146)
        rgb[58:174,24:95] = (180,95,52)
        rgb[58:174,95:120] = (65,33,15)
        confidence = np.full(guide.shape,.92,np.float32)
        for result in verify_regional(rgb,guide,proposed,confidence).values():
            self.assertTrue(result[110,110])
            self.assertFalse(result[110,145])
            self.assertTrue(result[guide].all())
            self.assertFalse((result & ~proposed).any())

    def test_abstains_when_no_extension_was_proposed(self):
        guide = np.zeros((64,64),bool)
        guide[10:42,22:50] = True
        rgb = np.zeros((*guide.shape,3),np.uint8)
        for result in verify_regional(rgb,guide,guide,np.ones(guide.shape)).values():
            np.testing.assert_array_equal(result,guide)

    def test_rescue_can_extend_a_verified_addition_below_the_regular_threshold(self):
        guide = np.zeros((80,150),bool)
        guide[20:55,20:52] = True
        checked = guide.copy()
        checked[20:55,52:59] = True
        foreground = np.zeros_like(guide)
        foreground[20:55,59:110] = True
        foreground[0:4,61:70] = True
        confidence = np.full(guide.shape,.52,np.float32)
        confidence[checked] = .9
        for result in recover_weak_extension(guide,checked,foreground,confidence).values():
            self.assertTrue(result[35,80])
            self.assertFalse(result[35,109])
            self.assertFalse(result[1,65])
            self.assertTrue(result[checked].all())


if __name__ == "__main__":
    unittest.main()
