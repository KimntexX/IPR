"""Native mask calculations use no segmentation or generative model."""
import unittest
import json
import tempfile
from pathlib import Path
import numpy as np
from PIL import Image
from click_segmentation import sha256
from preannotate_vision_geometry import polygon_mask, make_mask, foreground_click, prepare
from segmentation_training_corpus import CorpusStore


class VisionGeometryTests(unittest.TestCase):
    def test_hole_and_uncertainty_and_foreground_click(self):
        mask = polygon_mask((100, 100), [[[.1,.1],[.9,.1],[.9,.9],[.1,.9]]],
                            [[[.4,.4],[.6,.4],[.6,.6],[.4,.6]]], 4)
        self.assertEqual(mask[50,50], 0); self.assertEqual(mask[20,20], 255)
        self.assertEqual(mask[10,30], 128)
        point = foreground_click(mask, [.5,.5])
        self.assertEqual(mask[round(point[1]*100),round(point[0]*100)],255)

    def test_threshold_complement_and_occlusion_keep_unknowns(self):
        rgb=np.full((20,20,3),80,np.uint8)
        rgb[:,0:7]=10;rgb[:,7:12]=40
        tree=make_mask({'key':'tree','polygons':[[[0,0],[1,0],[1,1],[0,1]]],
                        'dark_threshold':[28,55]},rgb,{})
        self.assertTrue(np.all(tree[:,0:7]==255))
        self.assertTrue(np.all(tree[:,7:12]==128))
        self.assertTrue(np.all(tree[:,12:]==0))
        sky=make_mask({'key':'sky','complement':'tree'},rgb,{'tree':tree})
        self.assertTrue(np.all(sky[:,0:7]==0)); self.assertTrue(np.all(sky[:,7:12]==128))
        self.assertTrue(np.all(sky[:,12:]==255))
        remaining=make_mask({'key':'behind','polygons':[[[0,0],[1,0],[1,1],[0,1]]],
                            'subtract':['tree']},rgb,{'tree':tree})
        np.testing.assert_array_equal(remaining,sky)

    def test_empty_foreground_and_invalid_polygon_refused(self):
        with self.assertRaises(ValueError): polygon_mask((10,10),[[[-.1,0],[1,0],[1,1]]])
        with self.assertRaisesRegex(ValueError,'Empty'):
            make_mask({'key':'none','polygons':[]},np.zeros((10,10,3),np.uint8),{})

    def test_import_is_editable_ai_draft_and_never_overwrites(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory); source=root/'source.png'
            Image.new('RGB',(80,60),'white').save(source)
            catalog=root/'catalog.json'; guide=root/'guide.json'
            catalog.write_text(json.dumps({'cases':[{'id':'photo','image':str(source),
                'leakage_group':'session','split':'validation','manual_only':True,
                'vision_assistance_allowed':True}]}))
            guide.write_text(json.dumps({'photos':[{'case_id':'photo','source_sha256':sha256(source),
                'proxy_sha256':'declared visual proxy identity','objects':[{'key':'object','name':'test',
                'category':'other','extent':'visible object only','anchor':[.5,.5],
                'polygons':[[[.1,.1],[.9,.1],[.9,.9],[.1,.9]]]}]}]}))
            reviews=root/'reviews'; reviews.mkdir()
            result=prepare(guide,catalog,root/'drafts',root/'annotations',reviews,True)
            row=result['records'][0]['saved']; digest=sha256(row['truth'])
            self.assertEqual(row['status'],'preannotated_ai'); self.assertFalse(row['human_verified'])
            store=CorpusStore(catalog,root/'annotations',reviews)
            self.assertEqual(store.seed('photo',row['seed']['review_id'])[0].size,(80,60))
            with self.assertRaisesRegex(ValueError,'Aucun masque'): store.corpus_export()
            with self.assertRaisesRegex(ValueError,'already exists'):
                prepare(guide,catalog,root/'another-draft',root/'annotations',reviews,True)
            self.assertEqual(sha256(row['truth']),digest)


if __name__=='__main__': unittest.main()
