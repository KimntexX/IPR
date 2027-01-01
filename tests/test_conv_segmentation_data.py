from optional_dependencies import require
require('torch')
import unittest
import numpy as np
import torch
from conv_segmentation_data import letterbox, photo_balanced_indices, _compact_letterbox, materialize_example


class ConvolutionalDataTests(unittest.TestCase):
    def test_geometry_unknown_padding_and_click_polarity(self):
        rgb = np.full((16, 32, 3), 127, np.uint8)
        mask = np.zeros((32, 64), np.uint8); mask[8:24, 24:40] = 255
        image, truth, guides = letterbox(rgb, mask, [[.5,.5],[.1,.1]], [1,0], 32)
        self.assertEqual(tuple(image.shape), (1,3,32,32))
        self.assertTrue((truth[:,:,:8] == 128).all())
        self.assertTrue((truth[:,:,24:] == 128).all())
        self.assertEqual(truth[0,0,16,16].item(), 255)
        self.assertEqual(guides[0,0,16,16].item(), 1)
        self.assertEqual(truth[0,0,9,3].item(), 0)

    def test_disappearing_small_object_is_not_silently_background(self):
        mask = np.zeros((100,100),np.uint8);mask[0,0]=255
        with self.assertRaises(ValueError):
            letterbox(np.zeros((32,32,3),np.uint8), mask, [[.001,.001]], [1], 32)

    def test_compact_storage_materializes_identical_values_without_float_caches(self):
        rgb=np.full((16,32,3),137,np.uint8)
        mask=np.zeros((32,64),np.uint8);mask[8:24,24:40]=255
        prepared=_compact_letterbox(rgb,mask,[[.5,.5]],[1],32)
        self.assertEqual(prepared['rgb'].dtype,np.uint8)
        self.assertEqual(prepared['mask'].dtype,np.uint8)
        one,two=materialize_example(prepared),materialize_example(prepared)
        self.assertTrue(all(torch.equal(a,b) for a,b in zip(one,two)))
        self.assertEqual(one[0][0,0,16,16].item(),torch.tensor(137/255,dtype=torch.float32).item())

    def test_each_photo_gets_one_turn_per_cycle_despite_many_objects(self):
        rows = [{'split':'train','capture_id':'a'} for _ in range(30)]
        rows += [{'split':'train','capture_id':'b'}, {'split':'train','capture_id':'c'}]
        sampler = photo_balanced_indices(rows,1729)
        for _ in range(10):
            self.assertEqual({rows[next(sampler)]['capture_id'] for _ in range(3)}, {'a','b','c'})
        with self.assertRaises(ValueError):next(photo_balanced_indices([{'split':'validation'}],1))

    def test_object_cycles_without_replacement_preserve_photo_balance(self):
        rows = [{'split':'train','capture_id':'a'} for _ in range(30)]
        rows += [{'split':'train','capture_id':'b'},{'split':'train','capture_id':'c'}]
        stream = photo_balanced_indices(rows,1729)
        cycle = [next(stream) for _ in range(90)]
        self.assertEqual(sorted(i for i in cycle if i < 30), list(range(30)))
        self.assertEqual(cycle.count(30),30);self.assertEqual(cycle.count(31),30)
        repeated = photo_balanced_indices(rows,1729)
        self.assertEqual(cycle,[next(repeated) for _ in range(90)])


if __name__ == '__main__':
    unittest.main()
