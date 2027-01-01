from optional_dependencies import require
require('torch')
import unittest
import torch
import numpy as np
import io
from sam_photo_fit import adaptation_loss,mask_loss,portable_metrics,resized_prediction


class SamPhotoLossTests(unittest.TestCase):
    def test_postprocessing_does_not_clip_logits_before_interpolation(self):
        logits=torch.tensor([[[[100.,-1.],[100.,-1.]]]])
        prediction=resized_prediction(logits,0,(128,128))
        self.assertTrue(prediction[64,94])
        self.assertFalse(prediction[64,95])
        self.assertTrue((logits==torch.tensor([[[[100.,-1.],[100.,-1.]]]])).all())
        with self.assertRaises(ValueError):resized_prediction(logits,1,(128,128))

    def test_native_metric_scalars_roundtrip_with_secure_checkpoint_reader(self):
        values=portable_metrics({'iou':np.float64(.5),'count':np.int64(3),'valid':np.bool_(True)})
        stream=io.BytesIO()
        torch.save({'evaluations':values},stream)
        stream.seek(0)
        result=torch.load(stream,weights_only=True)
        self.assertEqual(result,{'evaluations':{'iou':.5,'count':3,'valid':True}})

    def target(self):
        return torch.tensor([[[[255,0],[128,255]]]],dtype=torch.uint8)

    def test_unknown_pixels_have_zero_gradient_and_all_scores_are_supervised(self):
        logits = torch.zeros(1,4,2,2,requires_grad=True)
        scores = torch.full((1,4),.5,requires_grad=True)
        loss = adaptation_loss(logits,scores,self.target())
        loss.backward()
        self.assertTrue((logits.grad[...,1,0]==0).all())
        self.assertTrue(torch.isfinite(logits.grad).all())
        self.assertTrue((scores.grad != 0).all())
        self.assertTrue((logits.grad[:,0] != 0).any())
        self.assertTrue((logits.grad[:,1:] != 0).any())

    def test_bad_reference_or_missing_candidate_is_refused(self):
        logits = torch.zeros(1,4,2,2)
        with self.assertRaises(ValueError):
            mask_loss(logits,torch.full((1,1,2,2),128))
        with self.assertRaises(ValueError):
            adaptation_loss(logits[:,:3],torch.zeros(1,3),self.target())
