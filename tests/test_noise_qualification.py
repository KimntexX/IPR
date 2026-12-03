import json
from pathlib import Path
import unittest

from noise_bench.qualification import normalized_law, qualify_plane


class NoiseQualificationTests(unittest.TestCase):
    def test_fewer_fit_levels_still_require_and_check_the_same_holdout(self):
        arguments = dict(white=12000, black=2000, dark_fit=[10., 10., 10.], dark_reserved=[10.],
                         flat_fit=[(s, .5 * s + 10, 32) for s in (500, 2000, 4000, 6000)])
        holdout = [(3000, 1510, 32)]
        self.assertEqual(qualify_plane(**arguments, flat_reserved=holdout), {'reason': 'level_count'})
        result = qualify_plane(**arguments, flat_reserved=holdout, minimum_flat_fit=4)
        self.assertAlmostEqual(result['shot_slope_dn'], .5)
        bad_holdout = [(3000, 3000, 32)]
        self.assertEqual(qualify_plane(**arguments, flat_reserved=bad_holdout, minimum_flat_fit=4),
                         {'reason': 'reserved_error'})
        self.assertEqual(qualify_plane(**arguments, flat_reserved=[], minimum_flat_fit=4),
                         {'reason': 'level_count'})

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
