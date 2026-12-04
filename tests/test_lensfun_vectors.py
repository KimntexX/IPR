"""The Lensfun fixture is what the reference computes from its own extract, and names its licence."""
import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    import numpy as np
    import make_lensfun_vectors as vectors
except ImportError:
    vectors = None


@unittest.skipIf(vectors is None, 'NumPy is not installed')
class LensfunVectors(unittest.TestCase):
    def setUp(self):
        self.fixture = json.loads(vectors.FIXTURE.read_text(encoding='utf-8'))

    def assertSame(self, found, kept, where=''):
        self.assertEqual(type(found), type(kept), where)
        if isinstance(kept, dict):
            self.assertEqual(found.keys(), kept.keys(), where)
            for key in kept:
                self.assertSame(found[key], kept[key], f'{where}/{key}')
        elif isinstance(kept, list):
            self.assertEqual(len(found), len(kept), where)
            for index, pair in enumerate(zip(found, kept)):
                self.assertSame(*pair, f'{where}/{index}')
        elif isinstance(kept, float):
            self.assertTrue(np.isclose(found, kept, rtol=1e-12, atol=1e-12), where)
        else:
            self.assertEqual(found, kept, where)

    def test_the_reference_gives_the_fixture(self):
        self.assertSame(vectors.expected(self.fixture['xml']), self.fixture['searches'])

    def test_the_extract_names_its_source_and_licence(self):
        for text in ('Lensfun', 'Attribution-ShareAlike', vectors.MANIFEST['commit']):
            self.assertIn(text, self.fixture['attribution'])


if __name__ == '__main__':
    unittest.main()
