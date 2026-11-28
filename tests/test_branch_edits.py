import unittest
import json
from pathlib import Path
import numpy as np
from scene_annotation_masks import refine_branch_edits


class BranchEditsTests(unittest.TestCase):
    def test_trim_stroke_keep_dark_branch_and_outside(self):
        rgb=np.full((100,100,3),120,np.uint8);rgb[10:90,48:52]=2
        old=np.zeros((100,100),np.uint8);old[10:90,48:52]=255
        tree=old.copy();tree[20:80,43:57]=255
        sky=255-tree
        result,opposite,region=refine_branch_edits(rgb,tree,sky,old,255-old,4)
        self.assertTrue(np.all(result[25:75,48:52]==255))
        self.assertTrue(np.all(result[25:75,43:46]==0))
        np.testing.assert_array_equal(result[~region],tree[~region])
        np.testing.assert_array_equal(opposite,255-result)

    def test_no_edit_is_identity(self):
        a=np.zeros((8,9),np.uint8);a[2,3]=128
        opposite=np.where(a==128,128,255-a).astype(np.uint8)
        out,sky,region=refine_branch_edits(np.full((8,9,3),50,np.uint8),a,opposite,a,opposite)
        np.testing.assert_array_equal(a,out);self.assertFalse(region.any())
        self.assertEqual(sky[2,3],128)

    def test_disconnected_dark_spot_not_added(self):
        rgb=np.full((100,100,3),120,np.uint8);rgb[50,50]=2
        a=np.zeros((100,100),np.uint8);t=a.copy();t[40,40]=255
        out,_,_=refine_branch_edits(rgb,t,255-t,a,255-a,12)
        self.assertEqual(out[50,50],0)

    def test_invalid_input(self):
        a=np.zeros((8,9),np.uint8);rgb=np.zeros((8,9,3),np.uint8)
        with self.assertRaises(ValueError):refine_branch_edits(rgb,a,a,a,a,0)
        a[0,0]=30
        with self.assertRaises(ValueError):refine_branch_edits(rgb,a,a,a,a)

    def test_new_user_revision_aborts_import(self):
        from test_segmentation_corpus import fixture,reviewed
        from refine_branch_corrections import run
        with fixture() as (root,source,store):
            parent=store.save({**reviewed(source),'category':'tree'})
            snapshot=root/'parents.json';snapshot.write_text(json.dumps([parent]))
            baseline=root/'baseline.json';baseline.write_text('{"records":[]}')
            store.save({**reviewed(source),'category':'tree','object_id':parent['object_id']})
            before=len(list(store.output.rglob('*')))
            with self.assertRaisesRegex(ValueError,'annotation changed'):
                run(snapshot,baseline,store.catalog_path,store.output,store.reviews_path,root/'drafts',True)
            self.assertEqual(before,len(list(store.output.rglob('*'))))

    def test_import_preserves_reviewed_parents_and_does_not_inherit_review(self):
        from test_segmentation_corpus import fixture,reviewed
        from refine_branch_corrections import run
        from click_segmentation import sha256
        with fixture() as (root,source,store):
            data=json.loads(store.catalog_path.read_text())
            data['cases'][0].update(split='validation',manual_only=True,vision_assistance_allowed=True)
            store.catalog_path.write_text(json.dumps(data))
            store.cases['photo-1'].update(data['cases'][0])
            parents=[store.save({**reviewed(source),'category':key}) for key in ['tree','sky']]
            snapshot=root/'parents.json';snapshot.write_text(json.dumps(parents))
            baseline=root/'baseline.json';baseline.write_text(json.dumps({'records':[
                {'object_id':p['object_id'],'mask':p['truth'],'mask_sha256':p['truth_sha256']} for p in parents]}))
            result=run(snapshot,baseline,store.catalog_path,store.output,store.reviews_path,root/'drafts',True)
            for p in parents:self.assertEqual(sha256(p['truth']),p['truth_sha256'])
            for row in result['records']:
                self.assertEqual(row['saved']['revision'],2)
                self.assertEqual(row['saved']['status'],'preannotated_ai')
                self.assertFalse(row['saved']['human_verified'])
                self.assertFalse(row['saved']['segmentation_eligible'])


if __name__=='__main__':unittest.main()
