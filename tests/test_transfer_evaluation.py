from optional_dependencies import require
require('torch', 'psutil')
import unittest
import numpy as np
from PIL import Image
from test_segmentation_corpus import fixture
from click_segmentation import sha256
from evaluate_transfer_segmentation import evaluation_example,scores,summarize


class EvaluationTests(unittest.TestCase):
    def test_proxy_collision_is_reported_without_relocating_native_click(self):
        with fixture() as (root,source,_):
            mask=np.zeros((60,80),np.uint8);mask[20,2]=255
            path=root/'mask.png';Image.fromarray(mask).save(path)
            row={'image':str(source),'truth':str(path),'source_sha256':sha256(source),
                 'truth_sha256':sha256(path),'points':[[2.1/80,20.1/60]],'labels':[1],'split':'validation'}
            rgb,target,points,labels=evaluation_example(row,32)
            self.assertEqual(rgb.shape,(32,32,3));self.assertEqual(labels,[0])
            self.assertAlmostEqual(points[0,0],row['points'][0][0])
            self.assertEqual(target[0,0],128)
            row['split']='test'
            with self.assertRaisesRegex(ValueError,'Validation only'):evaluation_example(row,32)

    def test_counts_exclude_unknown_pixels(self):
        truth=np.zeros((12,12),bool);truth[2:6,2:6]=True
        pred=truth.copy();pred[0,0]=True;pred[3,3]=False
        valid=np.ones_like(truth);valid[0,0]=False
        r=scores(pred,truth,valid,np.array([[.25,.25]]),[1])
        self.assertEqual(r['false_positive'],0);self.assertEqual(r['false_negative'],1)
        self.assertEqual(r['true_positive'],15);self.assertFalse(r['clicks_respected'])

    def test_summary_weights_photos_equally(self):
        rows=[{'mode':'m','case_id':cid,'category':'x','metrics':{'iou':v,'boundary_f':v,'clicks_respected':True}}
              for cid,v in [('a',1.),('a',1.),('b',0.)]]
        self.assertEqual(summarize(rows)['m']['iou_photo_macro_mean'],.5)


if __name__=='__main__':unittest.main()
