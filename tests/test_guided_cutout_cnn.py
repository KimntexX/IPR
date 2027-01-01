from optional_dependencies import require
require('torch')
import unittest

import numpy as np
import torch

from guided_cutout_cnn import GuidedCutout, boundary_loss, masked_loss
from study_guided_cutout_classical import expand
from study_guided_cutout_cnn import dilate, make_overview, overview_indices, predict


class GuidedCutoutTests(unittest.TestCase):
    def test_dilation_reaches_all_pixels_near_image_edges(self):
        rng = np.random.default_rng(1)
        for shape in [(3, 9), (64, 67), (7, 5), (192, 192)]:
            mask = rng.random(shape) < .09
            mask[0, 0] = True
            for radius in (1, 2, 4, 8, 16, 32):
                np.testing.assert_array_equal(dilate(mask, radius), expand(mask, radius))

    def test_initial_model_keeps_guide_including_at_tile_seams(self):
        torch.set_num_threads(2)
        model = GuidedCutout()
        guide = np.zeros((99, 135), bool)
        guide[4:75, 40:96] = True
        rgb = np.zeros((*guide.shape, 3), np.uint8)
        prediction = predict(model, rgb, guide, torch.device("cpu"), lambda: None, core=64)
        np.testing.assert_array_equal(prediction, guide)

    def test_unknown_and_outside_band_have_no_loss_gradient(self):
        logits = torch.zeros((1, 1, 2, 4), requires_grad=True)
        labels = torch.tensor([[[[0, 128, 255, 255], [0, 0, 0, 255]]]], dtype=torch.uint8)
        band = torch.tensor([[[[True, True, True, False], [False, False, True, True]]]])
        masked_loss(logits, labels, torch.zeros_like(logits), band).backward()
        self.assertTrue((logits.grad[(labels == 128) | ~band] == 0).all())
        self.assertTrue((logits.grad[(labels != 128) & band] != 0).all())

    def test_preservation_protects_correct_guide_pixels_without_reweighting_corrections(self):
        logits = torch.zeros((1, 1, 1, 4), requires_grad=True)
        labels = torch.tensor([[[[255, 0, 255, 0]]]], dtype=torch.uint8)
        guide = torch.tensor([[[[1., 0., 0., 1.]]]])
        band = torch.ones_like(labels, dtype=torch.bool)
        masked_loss(logits, labels, guide, band, preservation=(2, 4)).backward()
        expected = torch.tensor([[[[-2., 4., -3., 3.]]]])/24
        torch.testing.assert_close(logits.grad, expected)

    def test_boundary_target_follows_reference_and_skips_uncertain_neighbours(self):
        labels = torch.zeros((1, 1, 7, 11), dtype=torch.uint8)
        labels[:, :, :, 7:] = 255
        labels[0, 0, 3, 3] = 128
        logits = torch.zeros_like(labels, dtype=torch.float32, requires_grad=True)
        band = torch.ones_like(labels, dtype=torch.bool)
        boundary_loss(logits, labels, band).backward()
        self.assertLess(float(logits.grad[0, 0, 3, 6]), 0)
        self.assertGreater(float(logits.grad[0, 0, 3, 9]), 0)
        self.assertEqual(float(logits.grad[0, 0, 3, 4]), 0)
        self.assertEqual(float(logits.grad[0, 0, 0, 6]), 0)

    def test_overlapping_tiles_share_overview_coordinates(self):
        rgb = np.zeros((250, 390, 3), np.uint8)
        guide = np.zeros(rgb.shape[:2], bool)
        guide[8:210, 55:292] = True
        image, box = make_overview(rgb, guide)
        self.assertEqual(image.shape, (96, 96, 4))
        self.assertGreater(int(image[:, :, 3].max()), 0)
        first = overview_indices(box, -16, -8, 128)
        second = overview_indices(box, 48, -8, 128)
        np.testing.assert_array_equal(first[:, 8:], second[:, :8])


if __name__ == "__main__":
    unittest.main()
