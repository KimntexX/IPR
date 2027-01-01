from optional_dependencies import require
require('torch')
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import torch
from conv_fit_checkpoints import save_slot,latest_slot


class ResumeCheckpointTests(unittest.TestCase):
    def payload(self,step):
        return {'plan_sha256':'p','code_sha256':{'x':'h'},'model_id':'current',
                'completed_steps':step,'model':{'weight':torch.tensor([step],dtype=torch.float32)}}

    def test_corrupted_newer_slot_falls_back_to_previous_valid_state(self):
        with tempfile.TemporaryDirectory() as d:
            save_slot(d,'resume-a.pt',self.payload(128))
            b=save_slot(d,'resume-b.pt',self.payload(256));b.write_bytes(b'incomplete power-failure write')
            path,state,errors=latest_slot(d,'p',{'x':'h'},'current')
            self.assertEqual(path.name,'resume-a.pt');self.assertEqual(state['completed_steps'],128)
            self.assertEqual(len(errors),1)

    def test_interrupted_install_preserves_existing_checkpoint(self):
        with tempfile.TemporaryDirectory() as d:
            save_slot(d,'resume-a.pt',self.payload(128))
            with patch('conv_fit_checkpoints.os.replace',side_effect=OSError('interrupted rename')):
                with self.assertRaises(OSError):save_slot(d,'resume-a.pt',self.payload(256))
            _,state,_=latest_slot(d,'p',{'x':'h'},'current')
            self.assertEqual(state['completed_steps'],128)

    def test_plan_source_and_model_mismatch_are_refused(self):
        with tempfile.TemporaryDirectory() as d:
            save_slot(d,'resume-a.pt',self.payload(128))
            for plan,code,model in [('different',{'x':'h'},'current'),('p',{'x':'changed'},'current'),('p',{'x':'h'},'old')]:
                with self.assertRaises(ValueError):latest_slot(d,plan,code,model)

    def test_last_checkpoint_cannot_overwrite_or_escape_directory(self):
        with tempfile.TemporaryDirectory() as d:
            save_slot(d,'last.pt',self.payload(1024),replace=False)
            with self.assertRaises(FileExistsError):save_slot(d,'last.pt',self.payload(1),replace=False)
            with self.assertRaises(ValueError):save_slot(d,'../source.pt',self.payload(1))
