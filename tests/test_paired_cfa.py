import json
from pathlib import Path
import unittest

from optional_dependencies import require

require('numpy')
import numpy as np

from noise_bench import paired_cfa
from study_noise_qualification_thresholds import flat_tiles, tile_gate


FIXTURE = Path(__file__).resolve().parent / 'fixtures/noise-paired-cfa-parity-v1.json'


def fixture_mosaic(shape, frame, black, overrides, rectangles, dtype, wave):
    """Coefficients of 1, x, y, Px, Py, Px*Py, then absolute-DN rectangles."""
    image = np.full(shape, np.iinfo(dtype).max, dtype=dtype)
    for site, (dy, dx) in enumerate(((0, 0), (0, 1), (1, 0), (1, 1))):
        target = image[dy:shape[0] // 2 * 2:2, dx:shape[1] // 2 * 2:2]
        y, x = np.indices(target.shape, dtype=np.int64)
        px, py = wave[x % len(wave)], wave[y % len(wave)]
        c, sx, sy, ax, ay, axy = overrides.get(str(site), frame)
        values = black[site] + c + sx * x + sy * y + ax * px + ay * py + axy * px * py
        for rectangle in rectangles:
            if rectangle['site'] != site:
                continue
            left, top, width, height = rectangle['xywh']
            area = values[top:top + height, left:left + width]
            if 'set_dn' in rectangle:
                area[:] = rectangle['set_dn']
            elif 'add_px_dn' in rectangle:
                area += rectangle['add_px_dn'] * wave[np.arange(left, left + width) % len(wave)]
            else:
                area += rectangle['add_dn']
        if values.min() < 0 or values.max() > np.iinfo(dtype).max:
            raise ValueError('Synthetic input exceeds its sample encoding')
        target[:] = values
    return image


class PairedCfaTests(unittest.TestCase):
    def test_threshold_study_keeps_the_baseline_and_isolates_the_two_gates(self):
        rng = np.random.default_rng(42)
        shape = (384, 384)
        headrooms = (10000, 10000)
        common = np.full(shape, 1000.)
        noise_a, noise_b = (rng.normal(0, 12, size=shape) for _ in range(2))
        for label, illumination, offset, quadrants, drift in (
                ('baseline', common, 0, .05, .01),
                ('quadrant_nonuniformity', common + np.linspace(-80, 80, shape[1]), 0, .10, .01),
                ('mean_drift', common, 20, .05, .03)):
            with self.subTest(case=label):
                a, b = illumination + noise_a, illumination + noise_b + offset
                tiles = flat_tiles(a, b, headrooms)
                arguments = float(a.mean()), float(b.mean()), paired_cfa.subzone_span(a, b)
                expected = paired_cfa.measure_flat_site(a, b, headrooms)
                baseline = tile_gate(tiles, .05, .01, *arguments)
                self.assertEqual(baseline['detail'], expected['detail'])
                self.assertEqual(baseline['retained'], expected['retained_tiles'])
                candidate = tile_gate(tiles, quadrants, drift, *arguments)
                self.assertIsNone(candidate['detail'])
                self.assertEqual(candidate['retained'], 36)
                if label == 'baseline':
                    self.assertAlmostEqual(baseline['signal_dn'], expected['signal_dn'])
                    self.assertAlmostEqual(baseline['variance_dn2'], expected['variance_dn2'])
                else:
                    self.assertEqual(baseline['detail'], label)

    def test_porting_reference_vectors(self):
        fixture = json.loads(FIXTURE.read_text(encoding='utf-8'))
        defaults = fixture['defaults']
        wave = np.asarray(fixture['synthesis']['wave_period'], dtype=np.int64)
        for case in fixture['cases']:
            with self.subTest(case=case['name']):
                data = case['input']
                shapes = data.get('shapes_hw', [defaults['shape_hw']] * 2)
                capture_levels = defaults['levels']
                mosaics = []
                for frame, shape in zip(('a', 'b'), shapes, strict=True):
                    spec = data.get(frame, {})
                    mosaics.append(fixture_mosaic(
                        shape, spec.get('coefficients', defaults[frame]),
                        capture_levels[f'black_{frame}'], spec.get('sites', {}),
                        spec.get('rectangles', []), np.dtype(spec.get('dtype', 'uint16')), wave))
                measured = paired_cfa.measure_pair(*mosaics, kind=data['kind'],
                                                   **(capture_levels | data.get('levels', {})))
                self.assertEqual(measured.keys(), case['expected'].keys())
                for key in ('reason', 'roi_cells_xywh'):
                    self.assertEqual(measured[key], case['expected'][key])
                for result, expected in zip(measured['sites'], case['expected']['sites'], strict=True):
                    self.assertEqual(result.keys(), expected.keys())
                    for key, reference in expected.items():
                        if key in ('signal_dn', 'variance_dn2') and reference is not None:
                            self.assertAlmostEqual(result[key], reference, delta=fixture['float_tolerance'])
                        else:
                            self.assertEqual(result[key], reference)
