from optional_dependencies import require
require('torch')
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from click_segmentation import sha256
from prompted_conv_segmenter import MODEL_ID
from study_global_prompt_gate import run


class FrozenGateTests(unittest.TestCase):
    def fixture(self,folder):
        folder=Path(folder);plan=folder/'plan.json'
        data={'model_id':MODEL_ID,'steps':1024,'seeds':[1729,2718],
              'source_sha256':{n:sha256(Path(__file__).with_name(n)) for n in
                  ['study_global_prompt_gate.py','prompted_conv_segmenter.py','synthetic_prompt_shapes.py']},
              'model_config_sha256':sha256(Path(__file__).with_name('segmentation_model.json'))}
        return plan,folder/'result.json',data

    def test_changed_code_is_refused_before_cuda_or_output(self):
        with tempfile.TemporaryDirectory() as folder:
            plan,output,data=self.fixture(folder);data['source_sha256']['prompted_conv_segmenter.py']='changed'
            plan.write_text(json.dumps(data),encoding='utf-8')
            with patch('torch.cuda.is_available') as cuda,self.assertRaisesRegex(ValueError,'Source differs'):
                run(plan,output)
            cuda.assert_not_called();self.assertFalse(output.exists())

    def test_changed_configuration_is_refused_before_cuda_or_output(self):
        with tempfile.TemporaryDirectory() as folder:
            plan,output,data=self.fixture(folder);data['model_config_sha256']='changed'
            plan.write_text(json.dumps(data),encoding='utf-8')
            with patch('torch.cuda.is_available') as cuda,self.assertRaisesRegex(ValueError,'Model configuration differs'):
                run(plan,output)
            cuda.assert_not_called();self.assertFalse(output.exists())


if __name__=='__main__':unittest.main()
