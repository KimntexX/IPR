"""Contract of the classical comparator: python test_cfa_path_bench.py <iprCfaPathBench>."""
import array
import hashlib
import json
import math
import random
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

BENCH = None
SIZE = 256


def floats(values):
    return array.array('f', values).tobytes()


def noisy_mosaic(seed=7):
    generator = random.Random(seed)
    return [0.2 + generator.gauss(0.0, 0.02) for _ in range(SIZE * SIZE)]


class CfaPathBench(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name)

    def run_bench(self, values, *options, width=SIZE, height=SIZE, name='out'):
        source = self.root / f'{name}.input'
        source.write_bytes(floats(values))
        return subprocess.run([BENCH, '--input', str(source), '--output', str(self.root / name), '--width', str(width),
                               '--height', str(height), '--repeat', '2', *options], capture_output=True, text=True)

    def manifest(self, name='out'):
        return json.loads((self.root / f'{name}.json').read_text(encoding='utf-8'))

    def test_outputs_are_described_by_their_manifest(self):
        done = self.run_bench(noisy_mosaic(), '--denoise', '0,60')
        self.assertEqual(done.returncode, 0, done.stderr)
        manifest = self.manifest()
        self.assertEqual(manifest['units'], 'linear_camera_white_1_white_balanced_signed')
        self.assertRegex(manifest['engine_revision'], '^[0-9a-f]{40}$')
        for source in ('Demosaic.cpp', 'CameraDenoise.cpp'):
            self.assertRegex(manifest['source_sha256'][source], '^[0-9a-f]{64}$')
        rcd = (self.root / 'out.rcd.f32').read_bytes()
        self.assertEqual(len(rcd), SIZE * SIZE * 3 * 4)
        self.assertEqual(hashlib.sha256(rcd).hexdigest(), manifest['rcd']['sha256'])
        self.assertEqual(manifest['rcd']['range'], 'signed')
        self.assertTrue(manifest['rcd']['timing']['repeats_identical'])
        self.assertLessEqual(manifest['rcd']['timing']['elapsed_us_minimum'], manifest['rcd']['timing']['elapsed_us_maximum'])

    def test_strength_zero_leaves_the_rcd_output_untouched(self):
        self.assertEqual(self.run_bench(noisy_mosaic(), '--denoise', '0').returncode, 0)
        self.assertEqual((self.root / 'out.denoise-0.f32').read_bytes(), (self.root / 'out.rcd.f32').read_bytes())
        self.assertFalse(self.manifest()['denoise'][0]['changed_input'])

    def test_a_flat_mosaic_stays_flat(self):
        self.assertEqual(self.run_bench([0.25] * (SIZE * SIZE)).returncode, 0)
        rgb = array.array('f')
        rgb.frombytes((self.root / 'out.rcd.f32').read_bytes())
        self.assertLess(max(abs(value - 0.25) for value in rgb), 1e-5)

    def test_only_the_signed_range_lets_the_interpolation_go_below_zero(self):
        generator = random.Random(11)
        values = [generator.choice((0.0, 1.0)) for _ in range(SIZE * SIZE)]
        self.assertEqual(self.run_bench(values, '--median', 'off', name='signed').returncode, 0)
        self.assertEqual(self.run_bench(values, '--median', 'off', '--range', 'nonnegative', name='bounded').returncode, 0)
        self.assertLess(min(channel['minimum'] for channel in self.manifest('signed')['rcd']['statistics']), 0.0)
        self.assertGreaterEqual(min(channel['minimum'] for channel in self.manifest('bounded')['rcd']['statistics']), 0.0)

    def test_camera_rgb_input_skips_the_demosaic(self):
        done = self.run_bench(noisy_mosaic() * 3, '--kind', 'rgb', '--denoise', '40')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertNotIn('rcd', self.manifest())
        self.assertFalse((self.root / 'out.rcd.f32').exists())
        self.assertTrue((self.root / 'out.denoise-40.f32').exists())

    def test_an_existing_measurement_is_never_replaced(self):
        self.assertEqual(self.run_bench(noisy_mosaic()).returncode, 0)
        before = (self.root / 'out.rcd.f32').read_bytes()
        again = self.run_bench(noisy_mosaic(9))
        self.assertEqual(again.returncode, 1)
        self.assertIn('already exists', again.stderr)
        self.assertEqual((self.root / 'out.rcd.f32').read_bytes(), before)

    def test_invalid_inputs_write_nothing(self):
        cases = {
            'short': (noisy_mosaic()[:-1], ()),
            'nan': ([math.nan] + noisy_mosaic()[1:], ()),
            'pattern': (noisy_mosaic(), ('--pattern', 'RRGB')),
            'median': (noisy_mosaic(), ('--median', 'always')),
            'strength': (noisy_mosaic(), ('--denoise', '101')),
            'scale': (noisy_mosaic(), ('--pixel-scale', '0')),
        }
        for name, (values, options) in cases.items():
            with self.subTest(name):
                self.assertEqual(self.run_bench(values, *options, name=name).returncode, 1)
                self.assertFalse((self.root / f'{name}.json').exists())
                self.assertFalse((self.root / f'{name}.rcd.f32').exists())


if __name__ == '__main__':
    BENCH = str(Path(sys.argv.pop(1)).resolve())
    unittest.main()
