"""IPR's base styles: the files of the repository are the script's, and their curves hold their promises."""
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_ipr_profiles as styles  # noqa: E402


def tags(data):
    """{tag: values} of a little-endian profile."""
    assert data[:4] == b'II' + struct.pack('<H', 0x4352)
    start = struct.unpack('<I', data[4:8])[0]
    result = {}
    for i in range(struct.unpack('<H', data[start:start + 2])[0]):
        tag, kind, count = struct.unpack('<HHI', data[start + 2 + 12 * i:start + 10 + 12 * i])
        size = {2: 1, 3: 2, 4: 4, 10: 8, 11: 4}[kind] * count
        place = start + 10 + 12 * i
        offset = place if size <= 4 else struct.unpack('<I', data[place:place + 4])[0]
        raw = data[offset:offset + size]
        assert len(raw) == size
        if kind == 2:
            result[tag] = raw.rstrip(b'\0').decode('ascii')
        elif kind == 10:
            pairs = struct.unpack(f'<{2 * count}i', raw)
            result[tag] = [a / b for a, b in zip(pairs[::2], pairs[1::2])]
        else:
            result[tag] = list(struct.unpack(f'<{count}' + {3: 'H', 4: 'I', 11: 'f'}[kind], raw))
    return result


class IprProfileTests(unittest.TestCase):
    def test_the_repository_holds_what_the_script_writes(self):
        wanted = dict(styles.profiles())
        present = {p.name: p.read_bytes() for p in styles.FOLDER.glob('*.dcp')}
        self.assertEqual(sorted(wanted), sorted(present))
        for name, data in wanted.items():
            self.assertEqual(data, present[name], name)

    def test_each_camera_has_every_style_under_its_name(self):
        for name, data in styles.profiles():
            read = tags(data)
            camera, style = name.removesuffix('.dcp').split(' IPR ')
            self.assertEqual((read[50708], read[50936]), (camera, 'IPR ' + style))
            self.assertIn(camera, styles.CAMERAS)

    def test_the_curve_keeps_black_white_and_the_middle_grey(self):
        for camera in styles.CAMERAS.values():
            previous = None
            for style in styles.STYLES.values():
                points = styles.curve_points(style.contrast, camera['middle_grey'])
                self.assertEqual(points[0], (0.0, 0.0))
                self.assertAlmostEqual(points[-1][1], 1.0, places=12)
                self.assertTrue(all(b[0] > a[0] and b[1] > a[1] for a, b in zip(points, points[1:])))
                self.assertAlmostEqual(styles.tone(camera['middle_grey'], style.contrast, camera['middle_grey']), 0.18, places=12)
                # More contrast: darker shadows, brighter lights.
                shadow, light = (styles.tone(camera['middle_grey'] * f, style.contrast, camera['middle_grey']) for f in (.1, 4))
                if previous:
                    self.assertLess(shadow, previous[0])
                    self.assertGreater(light, previous[1])
                previous = shadow, light

    def test_a_grey_stays_grey_and_the_white_is_d50(self):
        for name, data in styles.profiles():
            forward = styles.rows(tags(data)[50964])
            for value, white in zip(styles.applied(forward, (1.0, 1.0, 1.0)), styles.D50):
                self.assertAlmostEqual(value, white, places=4, msg=name)
        for camera in styles.CAMERAS.values():
            for row in styles.rows(camera['correction']):
                self.assertAlmostEqual(sum(row), 1.0, places=9)

    def test_neutral_changes_no_saturation_and_vivid_the_most(self):
        tables = {name.split(' IPR ')[1]: tags(data).get(50982) for name, data in styles.profiles()}
        self.assertIsNone(tables['Neutral.dcp'])
        self.assertGreater(max(tables['Vivid.dcp'][1::3]), max(tables['Standard.dcp'][1::3]))
        for values in (tables['Standard.dcp'], tables['Vivid.dcp']):
            self.assertEqual(set(values[0::3]), {0.0})           # no hue shift
            self.assertEqual(values[1::3][-1], 1.0)               # a pure colour is not pushed further
            self.assertEqual(set(values[2::3]), {1.0})


if __name__ == '__main__':
    unittest.main()
