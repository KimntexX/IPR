import unittest

import numpy as np

from guided_contour_displacement import fit_weights, propose, transport


class ContourDisplacementTests(unittest.TestCase):
    def test_moves_a_shifted_edge_in_both_directions_and_leaves_uniform_guides(self):
        for edge in (24, 40):
            guide = np.zeros((80, 72), bool)
            guide[:, 32:] = True
            rgb = np.zeros((*guide.shape, 3), np.uint8)
            rgb[:, edge:, :] = 230
            result = propose(rgb, guide, np.array([4., 0, 0, 0, 0, -0.2, 0]))
            np.testing.assert_array_equal(result[40], rgb[40, :, 0] != 0)
            if edge == 24:
                result = propose(rgb, guide & False, np.ones(7))
                self.assertFalse(result.any())

    def test_transport_preserves_a_thin_connection_and_cannot_create_a_hole(self):
        guide = np.zeros((15, 19), bool)
        guide[3:12, 2:7] = guide[3:12, 12:17] = guide[7, 7:12] = True
        changes = np.zeros_like(guide, dtype=np.uint8)
        changes[7, 9] = changes[7, 4] = 2
        changes[0, 0] = 1
        np.testing.assert_array_equal(transport(guide, changes), guide)

    def test_fit_rewards_predictors_shared_by_gestures(self):
        weights = fit_weights([np.array([[1., -1.], [2., -1.]]), np.array([[3., -1.]])])
        self.assertGreater(weights[0], 0)
        self.assertLess(weights[1], 0)


if __name__ == "__main__":
    unittest.main()
