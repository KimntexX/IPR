from optional_dependencies import require
require('torch')
import unittest
import numpy as np
import torch
from synthetic_prompt_shapes import scene,example,held_out,training_batch


class SyntheticShapeTests(unittest.TestCase):
    def setUp(self):torch.set_num_threads(2)

    def test_same_image_can_target_either_disjoint_object_with_a_distant_tip(self):
        for horizontal in [False,True]:
            data=scene(np.random.default_rng(1729),2,horizontal)
            a,b=example(data,0,True),example(data,1,True)
            self.assertTrue(torch.equal(a[0],b[0]))
            self.assertEqual(int(((a[1]==255)&(b[1]==255)).sum()),0)
            for e in [a,b]:
                self.assertGreater(int(e[3].sum()),0)
                self.assertTrue((e[1][e[2][:,:1]==1]==255).all())
                self.assertTrue((e[1][e[2][:,1:]==1]==0).all())

    def test_heldout_is_deterministic_and_batch_contains_valid_peak_labels(self):
        items=list(held_out(900001))
        self.assertEqual(len(items),80)
        self.assertEqual(len({name for name,_ in items}),80)
        self.assertTrue(torch.equal(items[0][1][0],next(held_out(900001))[1][0]))
        image,target,guides,far=training_batch(np.random.default_rng(17),4)
        self.assertEqual(tuple(image.shape),(4,3,256,256))
        self.assertTrue((target[guides[:,:1]==1]==255).all())
        self.assertTrue((target[guides[:,1:]==1]==0).all())
        self.assertTrue((far.sum((1,2,3))>0).all())


if __name__=='__main__':unittest.main()
