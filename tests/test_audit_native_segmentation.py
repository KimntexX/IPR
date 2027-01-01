import copy
import tempfile
import unittest
from pathlib import Path
import numpy as np
from PIL import Image
from click_segmentation import sha256
from audit_native_segmentation import audit_native


class NativeMaskAuditTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.path = Path(self.folder.name)/'mask.png'
        a = np.zeros((8, 8), np.uint8); a[:2, :2] = 255; a[7, 7] = 128
        Image.fromarray(a).save(self.path)
        self.row = {'truth': str(self.path), 'truth_sha256': sha256(self.path),
                    'oriented_size': [8, 8], 'mask_pixels': {'background': 59, 'uncertain': 1, 'foreground': 4},
                    'bbox_xyxy_exclusive': [0, 0, 2, 2], 'points': [[.1, .1]], 'labels': [1]}

    def test_current_counts_are_a_three_label_mapping(self):
        self.assertEqual(audit_native(self.row)['mask_pixels']['uncertain'], 1)

    def test_invalid_metadata_and_obsolete_prompt_are_rejected(self):
        for key, value in [('mask_pixels', 4), ('oriented_size', [4, 4]),
                           ('bbox_xyxy_exclusive', [0, 0, 3, 3]), ('truth_sha256', 'changed'),
                           ('points', [[.9, .9]])]:
            row = copy.deepcopy(self.row); row[key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):audit_native(row)


if __name__ == '__main__':
    unittest.main()
