"""Cancellation must avoid reading pixels; no final-test leakage; unknown metrics."""
import json
from pathlib import Path
import tempfile
import unittest
import torch
from click_segmentation import sha256
from study_conv_segmentation import run, evaluate


class SmokeRunnerTests(unittest.TestCase):
    def fixture(self, folder, final_test=False):
        folder = Path(folder)
        rows = [{'object_id': str(i), 'source_sha256': 'source-'+str(i),
                 'capture_id': 'capture-'+str(i), 'leakage_group': 'session-'+str(i),
                 'split': split, 'reviewer': 'human', 'category': 'unclassified'}
                for i, split in enumerate(['train', 'train', 'test' if final_test else 'validation'])]
        manifest = folder/'input.json'; manifest.write_text(json.dumps({'objects': rows}), encoding='utf-8')
        flag = folder/'cancel'; flag.touch()
        plan = folder/'plan.json'
        plan.write_text(json.dumps({'manifest': str(manifest), 'manifest_sha256': sha256(manifest),
            'steps': 1, 'threads': 1, 'side': 512, 'seed': 1729, 'learning_rate': .001,
            'device': 'cpu', 'evaluation_steps': [],
            'asset_directory': str(folder/'assets'), 'cancel_flag': str(flag),
            'max_wall_seconds': 60, 'max_rss_bytes': 3*1024**3}), encoding='utf-8')
        return plan, folder/'result.json'

    def test_cancel_before_loading_does_not_require_or_read_pixel_files(self):
        with tempfile.TemporaryDirectory() as folder:
            plan, output = self.fixture(folder)
            result = run(plan, output)
            self.assertEqual(result['completion'], 'incomplete')
            self.assertIn('Cancelled', result['error'])
            self.assertFalse(result['training_started'])
            self.assertIsNone(result['checkpoint'])
            self.assertTrue(output.is_file())

    def test_final_test_is_refused_before_output_directory_or_learning(self):
        with tempfile.TemporaryDirectory() as folder:
            plan, output = self.fixture(folder, final_test=True)
            with self.assertRaisesRegex(ValueError, 'final-test'):run(plan, output)
            self.assertFalse(output.exists())
            self.assertFalse((Path(folder)/'assets').exists())

    def test_validation_metrics_exclude_unknown_padding(self):
        class FixedModel(torch.nn.Module):
            def forward(self, image, guides):
                return torch.tensor([[[[1.,1.],[1.,-1.]]]])
        truth = torch.tensor([[[[128,255],[0,0]]]], dtype=torch.uint8)
        records = evaluate(FixedModel(), [(torch.zeros(1,3,2,2),truth,torch.zeros(1,2,2,2))],
                           [{'object_id':'a','capture_id':'b','leakage_group':'c'}])
        self.assertEqual(records[0]['intersection'], 1)
        self.assertEqual(records[0]['union'], 2)
        self.assertEqual(records[0]['iou_512_letterbox'], .5)


if __name__ == '__main__':
    unittest.main()
