"""Contract tests of the B5 bench, independent of weights and private photos."""
from pathlib import Path
import tempfile
import unittest
import json

import numpy as np
from PIL import Image

import click_segmentation as bench
import segmentation_corpus as corpus
import make_segmentation_fixtures as fixtures


class ClickBenchTests(unittest.TestCase):
    def test_prompt_validation(self):
        for points, labels in [([], []), ([[1, .5]], [1]), ([[float('nan'), .5]], [1]),
                               ([[.5, .5]], [0]), ([[.5, .5]], [2]), ([[.5, .5]], [[1]])]:
            with self.subTest(points=points), self.assertRaises(ValueError):
                bench.validate_clicks(points, labels)

    def test_ranges_stay_in_connected_seed_components(self):
        rgb = np.zeros((12, 12, 3), dtype=np.uint8)
        rgb[1:4, 1:4] = [255, 0, 0]
        rgb[8:11, 8:11] = [255, 0, 0]
        for mode in ['color', 'luminance', 'combined']:
            mask = bench.range_mask(rgb, [[.2, .2]], [1], mode)
            self.assertEqual(int(mask.sum()), 9)
            self.assertFalse(mask[9, 9])

    def test_negative_clicks_remove_compatible_region(self):
        rgb = np.zeros((8, 8, 3), dtype=np.uint8)
        mask = bench.range_mask(rgb, [[.2, .2], [.8, .8]], [1, 0], 'combined')
        self.assertFalse(mask.any())

    def test_invalid_range_image_and_mode(self):
        for image, mode in [(np.zeros((2, 2, 3)), 'color'),
                            (np.zeros((2, 2, 3), np.uint8), 'other')]:
            with self.assertRaises(ValueError):
                bench.range_mask(image, [[.2, .2]], [1], mode)

    def test_known_iou_and_boundary(self):
        truth = np.zeros((20, 20), bool); truth[5:10, 5:10] = True
        same = bench.metrics(truth, truth)
        self.assertEqual(same['iou'], 1)
        self.assertEqual(same['boundary_f'], 1)
        shifted = np.roll(truth, 1, axis=1)
        self.assertAlmostEqual(bench.metrics(shifted, truth)['iou'], 20/30)
        self.assertEqual(bench.metrics(shifted, truth)['boundary_f'], 1)
        self.assertIsNone(bench.metrics(np.zeros_like(truth), np.zeros_like(truth))['iou'])
        self.assertEqual(bench.metrics(np.zeros_like(truth), truth)['boundary_f'], 0)

    def test_uncertain_pixels_are_not_silently_background(self):
        truth = np.zeros((20, 20), bool); truth[5:10, 5:10] = True
        prediction = truth.copy(); prediction[11, 11] = True
        valid = np.ones_like(truth); valid[11, 11] = False
        self.assertEqual(bench.metrics(prediction, truth, valid)['iou'], 1)
        with self.assertRaises(ValueError):
            bench.metrics(truth, truth, np.zeros_like(truth))

    def test_read_orientation_before_resizing(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)/'oriented.jpg'
            image = Image.new('RGB', (80, 40), 'red')
            exif = Image.Exif(); exif[274] = 6
            image.save(path, exif=exif)
            rgb, meta = bench.read_rgb(path, 40)
            self.assertEqual(meta['oriented_source_size'], [40, 80])
            self.assertEqual(rgb.shape, (40, 20, 3))

    def test_refuse_overwrite_before_loading_any_model(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)/'proof.json'; output.write_text('existing')
            with self.assertRaises(FileExistsError):
                bench.run('missing-manifest.json', output, checkpoint='missing-model.pt')
            self.assertEqual(output.read_text(), 'existing')

    def test_checkpoint_must_be_local(self):
        with self.assertRaises(ValueError):
            bench.Sam21('missing-model.pt', 8)

    def test_session_grouping_across_roots_and_missing_exif(self):
        with tempfile.TemporaryDirectory() as directory:
            roots = [Path(directory)/'a', Path(directory)/'b']
            for root in roots:
                root.mkdir()
                image = Image.new('RGB', (8, 8))
                exif = Image.Exif(); exif[272] = 'Test camera'
                exif[34665] = {36867: '2026:01:01 10:00:00'}
                image.save(root/'same-session.jpg', exif=exif)
                image.save(root/'unknown.jpg')
            inventory, manifest = corpus.collect([('a', roots[0]), ('b', roots[1])])
            self.assertEqual(len(inventory['records']), 4)
            self.assertEqual(len(manifest['cases']), 1)
            self.assertEqual(sum(row['session'] is None for row in inventory['records']), 2)

    def test_synthetic_fixture_generation_preserves_existing_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)/'fixtures'
            fixtures.create(root)
            self.assertEqual(len(list(root.glob('*-truth.png'))), 3)
            before = (root/'manifest.json').read_bytes()
            with self.assertRaises(FileExistsError):
                fixtures.create(root)
            self.assertEqual(before, (root/'manifest.json').read_bytes())

    def test_truth_clicks_and_uncertain_labels_are_checked_before_reduction(self):
        truth=np.zeros((10,10),np.uint8);truth[5,5]=255;truth[2,2]=128
        bench.validate_reference(truth,[[.5,.5]],[1])
        for points,labels in [([[.2,.2]],[1]),([[.1,.1]],[1]),([[.5,.5]],[0])]:
            with self.assertRaises(ValueError):bench.validate_reference(truth,points,labels)
        truth[9,9]=2
        with self.assertRaises(ValueError):bench.validate_reference(truth,[[.5,.5]],[1])

    def test_reserved_session_requires_explicit_final_evaluation(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);manifest=root/'manifest.json'
            manifest.write_text(json.dumps({'cases':[{'split':'reserve'}]}))
            with self.assertRaisesRegex(ValueError,'allow-reserve'):
                bench.run(manifest,root/'result.json',checkpoint='not-loaded.pt')


if __name__ == '__main__':
    unittest.main()
