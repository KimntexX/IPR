import unittest

import numpy as np

from guided_completion_photometry import decode_srgb, encode_view, rec2020_to_linear_srgb, tone_view


class CompletionPhotometryTests(unittest.TestCase):
    def test_neutral_round_trip_retains_all_srgb_codes(self):
        values = np.repeat(np.arange(256,dtype=np.uint8)[None,:,None],3,axis=2)
        np.testing.assert_array_equal(encode_view(decode_srgb(values),"neutral"),values)

    def test_exposure_and_shadows_preserve_channel_ratios_before_clipping(self):
        levels = np.array([[[.005,.015,.009],[.55,.6,.5]]],dtype=np.float32)
        for mode in ("exposure","shadows"):
            rgb = tone_view(levels,mode)
            np.testing.assert_allclose(rgb[:,:,0]/rgb[:,:,1],levels[:,:,0]/levels[:,:,1])
        gains = tone_view(levels,"shadows")/levels
        self.assertGreater(gains[0,0,0],gains[0,1,0])

    def test_matrix_preserves_neutral_and_keeps_extended_values_before_encoding(self):
        rgb = np.array([[[-.1,-.1,-.1],[1.5,1.5,1.5]]],dtype=np.float32)
        np.testing.assert_allclose(rec2020_to_linear_srgb(rgb),rgb,atol=1e-6)
        np.testing.assert_array_equal(encode_view(rgb,"neutral"),[[[0,0,0],[255,255,255]]])


if __name__ == "__main__":
    unittest.main()
