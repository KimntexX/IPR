from optional_dependencies import require
require('torch')
import unittest
import torch
from conv_augmentation import augment, transform
from prompted_conv_segmenter import segmentation_loss


class GeometryTests(unittest.TestCase):
    def example(self):
        target = torch.zeros((1, 1, 96, 96), dtype=torch.uint8)
        target[..., 30:60, 30:60] = 255
        rgb = target.expand(1, 3, 96, 96).float()/255
        guides = torch.zeros((1, 2, 96, 96))
        guides[0, 0, 45, 45] = 1
        guides[0, 1, 15, 15] = 1
        return rgb, target, guides

    def test_identity_and_double_mirror_are_exact(self):
        original = self.example()
        for a, b in zip(original, transform(original, False, 0, 0)):
            self.assertTrue(torch.equal(a, b))
        flipped = transform(original, True, 0, 0)
        for a, b in zip(original, transform(flipped, True, 0, 0)):
            self.assertTrue(torch.equal(a, b))
        self.assertEqual(float(flipped[2][0, 0, 45, 50]), 1.)

    def test_translation_preserves_labels_clicks_and_unknown_padding(self):
        rgb, target, guides = transform(self.example(), True, 4, -3)
        self.assertTrue((target[..., :4] == 128).all())
        self.assertTrue((target[..., -3:, :] == 128).all())
        self.assertEqual(float(guides[0, 0, 42, 54]), 1.)
        self.assertEqual(int(target[0, 0, 42, 54]), 255)
        self.assertTrue(torch.equal(rgb[:, :1][target != 128], (target[target != 128] == 255).float()))
        logits = torch.zeros_like(target, dtype=torch.float32, requires_grad=True)
        segmentation_loss(logits, target, guides).backward()
        self.assertTrue((logits.grad[target == 128] == 0).all())

    def test_stateless_replay_preserves_input_and_all_clicks(self):
        original = self.example()
        saved = [t.clone() for t in original]
        for step in range(32):
            result, meta = augment(original, 1729, step, 0)
            repeated, other = augment(original, 1729, step, 0)
            self.assertEqual(meta, other)
            self.assertGreaterEqual(int((result[1] == 255).sum()), .8*900)
            for a, b in zip(result, repeated):
                self.assertTrue(torch.equal(a, b))
            self.assertEqual(int((result[2] == 1).sum()), 2)
        for a, b in zip(original, saved):
            self.assertTrue(torch.equal(a, b))

    def test_invalid_geometry_refused(self):
        with self.assertRaises(ValueError):
            transform(self.example(), False, 96, 0)
