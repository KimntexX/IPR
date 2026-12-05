import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compare_decoders


class CompareDecoders(unittest.TestCase):
    def test_any_value_counts(self):
        before = {'sensor': {'white': 16383, 'black': [512, 512]}, 'preview': 'a'}
        self.assertEqual(compare_decoders.differences(before, {'sensor': {'white': 16383, 'black': [512, 512]}, 'preview': 'a'}), [])
        self.assertEqual(compare_decoders.differences(before, {'sensor': {'white': 16383, 'black': [512, 513]}}), ['preview', 'sensor.black'])
        self.assertEqual(compare_decoders.differences({'sensor': {'error': 'x'}}, before), ['preview', 'sensor.black', 'sensor.error', 'sensor.white'])

    def test_copies_are_one_photo(self):
        with tempfile.TemporaryDirectory() as folder:
            for name, content in (('a.CR2', b'one'), ('b/a copy.cr2', b'one'), ('c.CR3', b'two'), ('d.jpg', b'three')):
                path = Path(folder) / name
                path.parent.mkdir(exist_ok=True)
                path.write_bytes(content)
            self.assertEqual([path.name for path in compare_decoders.photos([folder])], ['a.CR2', 'c.CR3'])


if __name__ == '__main__':
    unittest.main()
