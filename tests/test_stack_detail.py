import json
import math
from pathlib import Path
import unittest

from optional_dependencies import require

require('numpy')

import numpy as np

from bayer_drizzle import bayer_drizzle
from stack_detail_audit import edge_metrics, flat_metrics, star_metrics


class BayerDrizzleTests(unittest.TestCase):
    def test_parity(self):
        fixture = json.loads((Path(__file__).parent / 'fixtures/bayer-drizzle-parity-v1.json').read_text())
        for case in fixture['cases']:
            with self.subTest(case=case['name']):
                masks = case.get('valid_masks')
                if masks is not None:
                    masks = [None if mask is None else np.asarray(mask) for mask in masks]
                actual, weights = bayer_drizzle(
                    case['frames'], case.get('transforms', [fixture['identity']] * len(case['frames'])),
                    case.get('pattern', 'RGGB'), case['reference_hw'], scale=case['scale'],
                    pixfrac=case['pixfrac'], frame_weights=case.get('frame_weights'), valid_masks=masks)
                expected, expected_weights = np.zeros_like(actual), np.zeros_like(weights)
                for y, x, channel, value, weight in case['expected']:
                    expected[y, x, channel], expected_weights[y, x, channel] = value, weight
                np.testing.assert_allclose(actual, expected, rtol=0, atol=1e-12)
                np.testing.assert_allclose(weights, expected_weights, rtol=0, atol=1e-12)

    def test_rejects_nonfinite_samples_and_negative_weights(self):
        for frames, weights in (([[[float('nan')]]], [1]), ([[[1]]], [-1])):
            with self.subTest(frames=frames):
                with self.assertRaises(ValueError):
                    bayer_drizzle(frames, [np.eye(3)], 'RGGB', (1, 1), frame_weights=weights)


class StackDetailTests(unittest.TestCase):
    def test_slanted_edge_recovers_known_frequency_and_colour_offsets(self):
        rect, line, sigma = (0, 0, 40, 48), (20, 24, 1, 0.21), .9
        expected = math.sqrt(math.log(2)) / (math.sqrt(2) * math.pi * sigma)
        for scale in (1, 2):
            with self.subTest(scale=scale):
                y, x = (np.indices((48 * scale, 40 * scale)) + .5) / scale
                distance = (x - 20 + .21 * (y - 24)) / math.hypot(1, .21)
                rgb = np.stack([.5 + .4 * np.vectorize(math.erf)((distance - delta) / (math.sqrt(2) * sigma))
                                for delta in (.45, 0, -.3)], axis=-1)
                result = edge_metrics(rgb, rect, line, scale)
                self.assertAlmostEqual(result['mtf50_cycles_per_native_pixel'], expected, delta=.024)
                np.testing.assert_allclose(result['fringe_rb_vs_g_native_px'], [.45, -.3], rtol=0, atol=.02)
                self.assertLess(result['overshoot'], .002)

    def test_gaussian_star_units_and_saturation(self):
        for scale in (1, 2):
            with self.subTest(scale=scale):
                y, x = (np.indices((32 * scale, 32 * scale)) + .5) / scale - 16
                star = .03 + .85 * np.exp(-.5 * ((x / 1.5)**2 + (y / 2.5)**2))
                result = star_metrics(star, (0, 0, 32, 32), scale)
                self.assertAlmostEqual(result['fwhm_major_native_px'], 2.5 * math.sqrt(8 * math.log(2)), places=5)
                self.assertAlmostEqual(result['fwhm_minor_native_px'], 1.5 * math.sqrt(8 * math.log(2)), places=5)
                rgb = np.stack((star * 2, star, star), axis=-1)
                with self.assertRaisesRegex(ValueError, 'Saturated'):
                    star_metrics(rgb, (0, 0, 32, 32), scale, saturation=1.0)

    def test_grid_metric_and_uncovered_roi(self):
        y, x = np.indices((32, 32))
        flat = .4 + .001 * x + .01 * (-1.)**(x + y)
        result = flat_metrics(flat, (0, 0, 16, 16), 2)
        self.assertAlmostEqual(result['grid_peak_to_peak'], .02)
        self.assertAlmostEqual(result['noise_std'], .01, places=4)
        weights = np.ones_like(flat)
        weights[3, 5] = 0
        with self.assertRaisesRegex(ValueError, 'uncovered'):
            flat_metrics(flat, (0, 0, 16, 16), 2, weights)
