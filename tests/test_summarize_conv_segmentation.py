import unittest
from summarize_conv_segmentation import grouped_iou


class WeightingTests(unittest.TestCase):
    def test_many_objects_on_one_photo_do_not_count_as_many_photos(self):
        rows=[{'object_id':str(i),'capture_id':'a','leakage_group':'g1','iou_512_letterbox':1.} for i in range(10)]
        rows.extend([{'object_id':'b','capture_id':'b','leakage_group':'g2','iou_512_letterbox':0.},
                     {'object_id':'c','capture_id':'c','leakage_group':'g2','iou_512_letterbox':0.}])
        r=grouped_iou(rows)
        self.assertAlmostEqual(r['mean_object_iou'],10/12)
        self.assertAlmostEqual(r['mean_capture_iou'],1/3)
        self.assertAlmostEqual(r['mean_group_iou'],.5)

    def test_duplicate_or_undefined_score_is_rejected(self):
        r={'object_id':'a','capture_id':'b','leakage_group':'c','iou_512_letterbox':.5}
        for rows in [[],[r,r],[{**r,'iou_512_letterbox':None}],[{**r,'iou_512_letterbox':float('nan')}]]:
            with self.assertRaises(ValueError):grouped_iou(rows)


if __name__=='__main__':unittest.main()
