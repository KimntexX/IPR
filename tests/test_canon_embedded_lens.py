import json
from pathlib import Path
import struct
import unittest

from canon_embedded_lens import decode_lens_payload, r6_iii_full_frame_vignette_knots


FIXTURE = Path(__file__).with_name('fixtures') / 'canon-embedded-lens-parity-v1.json'


def build_payload(case):
    payload = bytearray(case['payload_size'])
    for offset, words in case['words_at_byte_offset'].items():
        struct.pack_into(f'<{len(words)}H', payload, int(offset), *words)
    return bytes(payload)


class EmbeddedLensTests(unittest.TestCase):
    def test_ctmd_payload_vectors(self):
        fixture = json.loads(FIXTURE.read_text(encoding='utf-8'))
        for case in fixture['cases']:
            with self.subTest(case=case['name']):
                payload = build_payload(case)
                if 'expected_error' in case:
                    with self.assertRaisesRegex(ValueError, case['expected_error']):
                        decode_lens_payload(payload)
                    continue
                curves = decode_lens_payload(payload)
                count = case['words_at_byte_offset']['0'][0]
                knots = r6_iii_full_frame_vignette_knots(curves, case['focal_mm'])
                self.assertEqual(len(knots), count)
                self.assertEqual(len(curves.curves_q14), 3)
                for sample in case['expected_samples']:
                    i = sample['index']
                    self.assertEqual(curves.positions[i], sample['position'])
                    self.assertEqual(curves.peripheral_illumination[i], sample['illumination'])
                    self.assertEqual([curve[i] for curve in curves.curves_q14], sample['q14'])
                    for actual, expected in zip(knots[i], sample['knot'], strict=True):
                        self.assertAlmostEqual(actual, expected, delta=fixture['tolerance'])

    def test_vignette_calibration_rejects_focal_lengths_outside_its_domain(self):
        fixture = json.loads(FIXTURE.read_text(encoding='utf-8'))
        curves = decode_lens_payload(build_payload(fixture['cases'][0]))
        for focal_mm in (float('nan'), 23, 106):
            with self.subTest(focal_mm=focal_mm):
                with self.assertRaises(ValueError):
                    r6_iii_full_frame_vignette_knots(curves, focal_mm)
