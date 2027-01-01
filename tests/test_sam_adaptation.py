from optional_dependencies import require
require('torch')
import unittest
import torch
from sam_adaptation import prepare_heads


class HeadPreparationTests(unittest.TestCase):
    def test_only_explicit_heads_are_trainable(self):
        model = torch.nn.Module()
        for name in ('image_encoder', 'sam_prompt_encoder', 'sam_mask_decoder', 'memory_encoder'):
            model.add_module(name, torch.nn.Linear(2, 2))
        report = prepare_heads(model)
        self.assertEqual(report['total_parameters'], 24)
        self.assertEqual(report['trainable_parameters'], 12)
        self.assertFalse(model.image_encoder.training)
        self.assertFalse(model.memory_encoder.training)
        self.assertTrue(model.sam_mask_decoder.training)
        for name, parameter in model.named_parameters():
            self.assertEqual(parameter.requires_grad, name.startswith(('sam_prompt_encoder.', 'sam_mask_decoder.')))

    def test_missing_contract_is_refused(self):
        with self.assertRaises(ValueError):
            prepare_heads(torch.nn.Linear(2, 2))
