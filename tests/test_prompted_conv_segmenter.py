"""Contract tests on synthetic tensors, never fit or inspect the photo reserve."""
import unittest
import io
import torch
from prompted_conv_segmenter import PromptedConvSegmenter, prompt_maps, segmentation_loss


class ConvolutionalCandidateTests(unittest.TestCase):
    def setUp(self):
        torch.set_num_threads(2)
        torch.manual_seed(1729)
        self.model = PromptedConvSegmenter(width=4)
        self.rgb = torch.rand(1, 3, 33, 47)
        self.guides = prompt_maps([[.3, .4], [.8, .6]], [1, 0], 33, 47)

    def test_repeated_prompt_decode_reuses_unchanged_image_features(self):
        with torch.inference_mode():
            features = self.model.encode(self.rgb)
            snapshots = [f.clone() for f in features]
            first = self.model.decode(features, self.guides)
            self.assertEqual(first.shape, (1, 1, 33, 47))
            self.assertTrue(torch.equal(first, self.model(self.rgb, self.guides)))
            changed = self.model.decode(features, 1-self.guides)
            self.assertFalse(torch.equal(first, changed))
            for f, saved in zip(features, snapshots):
                self.assertTrue(torch.equal(f, saved))

    def test_training_gradient_reaches_encoder_and_decoder(self):
        logits = self.model(self.rgb, self.guides)
        mask = torch.zeros_like(logits, dtype=torch.uint8)
        mask[:, :, 5:15, 5:15] = 255
        loss = segmentation_loss(logits, mask)
        loss.backward()
        for parameter in self.model.parameters():
            self.assertIsNotNone(parameter.grad)
            self.assertTrue(torch.isfinite(parameter.grad).all())
        self.assertGreater(self.model.encoder[0][0].weight.grad.abs().sum().item(), 0)

    def test_optimizer_and_checkpoint_resume_on_synthetic_data(self):
        optimizer = torch.optim.Adam(self.model.parameters(), lr=1e-3)
        mask = torch.zeros(1, 1, 33, 47, dtype=torch.uint8)
        mask[:, :, 5:15, 5:15] = 255
        before = self.model.encoder[0][0].weight.detach().clone()
        segmentation_loss(self.model(self.rgb, self.guides), mask).backward()
        optimizer.step(); optimizer.zero_grad(set_to_none=True)
        self.assertFalse(torch.equal(before, self.model.encoder[0][0].weight))
        with io.BytesIO() as stream:
            torch.save({'model': self.model.state_dict(), 'optimizer': optimizer.state_dict(), 'step': 1}, stream)
            stream.seek(0); saved = torch.load(stream, weights_only=True)
        restored = PromptedConvSegmenter(width=4)
        restored.load_state_dict(saved['model'])
        resumed_optimizer = torch.optim.Adam(restored.parameters(), lr=1e-3)
        resumed_optimizer.load_state_dict(saved['optimizer'])
        for model, opt in [(self.model, optimizer), (restored, resumed_optimizer)]:
            segmentation_loss(model(self.rgb, self.guides), mask).backward()
            opt.step(); opt.zero_grad(set_to_none=True)
        self.assertEqual(saved['step'], 1)
        for original, resumed in zip(self.model.parameters(), restored.parameters()):
            self.assertTrue(torch.equal(original, resumed))

    def test_unknown_pixels_have_no_gradient_and_do_not_affect_loss(self):
        logits = torch.zeros(1, 1, 8, 8, requires_grad=True)
        mask = torch.zeros_like(logits, dtype=torch.uint8); mask[:, :, :2] = 128
        a = segmentation_loss(logits, mask)
        other = logits.detach().clone(); other[:, :, :2] = 100
        self.assertEqual(a.item(), segmentation_loss(other, mask).item())
        a.backward(); self.assertEqual(logits.grad[:, :, :2].abs().sum().item(), 0)
        with self.assertRaises(ValueError):
            segmentation_loss(logits, torch.full_like(mask, 128))

    def test_prompt_polarity_and_validation(self):
        self.assertEqual(self.guides[0, 0, int(.4*33), int(.3*47)].item(), 1)
        self.assertEqual(self.guides[0, 1, int(.6*33), int(.8*47)].item(), 1)
        for points, labels in [([], []), ([[1., .3]], [1]), ([[float('nan'), .3]], [1]), ([[.2,.3]], [0])]:
            with self.subTest(points=points), self.assertRaises(ValueError):
                prompt_maps(points, labels, 33, 47)

    def test_invalid_rgb_guides_and_feature_pyramid_refused(self):
        for rgb in [None, torch.zeros(1,4,33,47), torch.zeros(1,3,4,4), self.rgb*0+float('nan'), self.rgb+2, self.rgb.double()]:
            with self.subTest(rgb=type(rgb)), self.assertRaises(ValueError):self.model.encode(rgb)
        features = self.model.encode(self.rgb)
        for guides in [self.guides[:, :1], self.guides[:, :, :10], self.guides+2]:
            with self.assertRaises(ValueError):self.model.decode(features, guides)
        with self.assertRaises(ValueError):self.model.decode(features[:2], self.guides)
        with self.assertRaises(ValueError):self.model.decode(features, self.guides.double())
        with self.assertRaises(ValueError):self.model.decode([None]*4, self.guides)
        with self.assertRaises(ValueError):self.model.decode(features, None)


if __name__ == '__main__':
    unittest.main()
