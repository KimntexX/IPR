import json
from pathlib import Path
import unittest

from optional_dependencies import require

require('numpy')
import numpy as np

from noise_bench.paired_cfa import measure_pair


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
                measured = measure_pair(*mosaics, kind=data['kind'],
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
