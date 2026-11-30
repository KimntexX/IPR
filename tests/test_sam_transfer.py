from optional_dependencies import require
require('torch')
import copy
import unittest
import numpy as np
from sam_transfer_data import check_disjoint,prompt_interiors,training_prompt


class TransferTests(unittest.TestCase):
    def row(self,split):
        return {'split':split,'source_sha256':split,'capture_id':split,
                'leakage_group':'Canon EOS 60D|2026-01-01' if split=='train' else 'other|2026-01-02',
                'camera':'Canon EOS 60D'}

    def test_split_and_event_guards(self):
        train=self.row('train');val=self.row('validation');check_disjoint([train],[val])
        for key in ['source_sha256','capture_id','leakage_group']:
            with self.assertRaisesRegex(ValueError,'crosses'):check_disjoint([train],[{**val,key:train[key]}])
        with self.assertRaisesRegex(ValueError,'quarantined'):
            check_disjoint([{**train,'leakage_group':'Canon EOS 60D|2025-10-08'}],[val])
        with self.assertRaises(ValueError):check_disjoint([val],[train])

    def test_training_prompt_is_deterministic_and_uses_known_interiors(self):
        target=np.full((512,512),128,np.uint8);target[80:300,80:300]=255;target[340:480,340:480]=0
        small,positive,negative=prompt_interiors(target)
        self.assertTrue(len(positive)>0 and len(negative)>0)
        self.assertTrue(np.all(small[0,0].numpy()[positive[:,0],positive[:,1]]==255))
        self.assertTrue(np.all(small[0,0].numpy()[negative[:,0],negative[:,1]]==0))
        ex={'points':[[.3,.3]],'labels':[1],'positive':positive,'negative':negative}
        before=copy.deepcopy(ex)
        for step in range(8):
            a,b=training_prompt(ex,1729,step,device='cpu');c,d=training_prompt(ex,1729,step,device='cpu')
            self.assertTrue(a.equal(c) and b.equal(d));self.assertEqual(b[0,0],1)
            self.assertTrue((a>=0).all() and (a<1024).all())
            for point,label in zip(a[0,1:].numpy(),b[0,1:].numpy()):
                x,y=(point/4).astype(int);self.assertEqual(small[0,0,y,x],255 if label else 0)
        self.assertEqual(ex['points'],before['points']);self.assertEqual(ex['labels'],before['labels'])


if __name__=='__main__':unittest.main()
