import json
from pathlib import Path
import unittest

from noise_bench.qualification import normalized_law, qualify_plane


class NoiseQualificationTests(unittest.TestCase):
    def test_porting_reference_vectors(self):
        path = Path(__file__).resolve().parent / 'fixtures/noise-qualification-parity-v1.json'
        fixture = json.loads(path.read_text(encoding='utf-8'))
        tolerance = fixture['float_tolerance']
        for case in fixture['cases']:
            with self.subTest(case=case['name']):
                calculated = qualify_plane(**case['input'])
                expected = case['expected']
                if 'reason' in expected:
                    self.assertEqual(calculated, expected)
                    continue
                a = calculated['shot_slope_dn']
                b = calculated['read_variance_dn2']
                self.assertAlmostEqual(a, expected['shot_slope_dn'], delta=tolerance)
                self.assertAlmostEqual(b, expected['read_variance_dn2'], delta=tolerance)
                for value, reference in zip(normalized_law(a, b, 10000),
                                            expected['normalized_at_divisor_10000'], strict=True):
                    self.assertAlmostEqual(value, reference, delta=tolerance)
