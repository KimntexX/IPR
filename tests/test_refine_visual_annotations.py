"""Fine visual drafts keep actual union edges and immutable user revisions."""
import json
import unittest
import numpy as np
from PIL import Image,ImageFilter
from click_segmentation import sha256
from refine_visual_annotations import local_extrema,fine_mask,check_parent,run,with_occlusions,extend_hair
from test_segmentation_corpus import fixture,reviewed


class FineVisualTests(unittest.TestCase):
    def test_separable_extrema_match_rank_filter_including_image_edges(self):
        a=np.random.default_rng(5).integers(0,256,(21,24),dtype=np.uint8)
        original=a.copy()
        for radius in (1,2,6):
            lo,hi=local_extrema(a,radius)
            np.testing.assert_array_equal(lo,np.asarray(Image.fromarray(a).filter(ImageFilter.MinFilter(2*radius+1))))
            np.testing.assert_array_equal(hi,np.asarray(Image.fromarray(a).filter(ImageFilter.MaxFilter(2*radius+1))))
        np.testing.assert_array_equal(a,original)

    def test_union_has_no_internal_unknown_seam_and_hole_is_preserved(self):
        spec={'native_size':[100,100],'polygons':[
            [[.1,.1],[.6,.1],[.6,.9],[.1,.9]],[[.4,.1],[.9,.1],[.9,.9],[.4,.9]]],
            'holes':[[[.7,.4],[.8,.4],[.8,.6],[.7,.6]]],
            'unknown_polygons':[[[0,0],[1,0],[1,1],[0,1]]],
            'uncertainty_px':1,'unknown_band_radius_px':3}
        a=fine_mask(spec)
        self.assertEqual(a[50,40],255);self.assertEqual(a[50,60],255)
        self.assertEqual(a[50,75],0);self.assertEqual(a[50,10],128)
        self.assertEqual(a[50,15],255)

    def test_invalid_or_empty_contour_refused(self):
        for polygons in ([],[[[0,0],[float('nan'),0],[1,1]]]):
            with self.assertRaises(ValueError):fine_mask({'native_size':[20,20],'polygons':polygons})

    def test_visible_foreground_excluded_and_uncertain_edge_not_forced(self):
        back={'object_id':'back','case_id':'photo','native_size':[100,100],
              'polygons':[[[0,0],[1,0],[1,1],[0,1]]],'subtract_objects':['front']}
        front={'object_id':'front','case_id':'photo','native_size':[100,100],
               'polygons':[[[.4,.4],[.6,.4],[.6,.6],[.4,.6]]]}
        a=with_occlusions(back,{'front':front})
        self.assertEqual(a[50,50],0);self.assertEqual(a[50,40],128);self.assertEqual(a[20,20],255)
        with self.assertRaisesRegex(ValueError,'dependency'):
            with_occlusions(back,{'front':{**front,'case_id':'other'}})

    def test_nested_occlusion_uses_visible_foreground_and_rejects_cycles(self):
        full=[[[0,0],[1,0],[1,1],[0,1]]]
        a={'object_id':'a','case_id':'p','native_size':[30,30],'polygons':full,'subtract_objects':['b']}
        b={'object_id':'b','case_id':'p','native_size':[30,30],
           'polygons':[[[.2,.2],[.8,.2],[.8,.8],[.2,.8]]],'subtract_objects':['c']}
        c={'object_id':'c','case_id':'p','native_size':[30,30],
           'polygons':[[[.4,.4],[.6,.4],[.6,.6],[.4,.6]]]}
        mask=with_occlusions(a,{'a':a,'b':b,'c':c})
        self.assertEqual(mask[15,15],255);self.assertEqual(mask[15,8],0)
        with self.assertRaisesRegex(ValueError,'Cyclic'):
            with_occlusions(a,{'a':a,'b':{**b,'subtract_objects':['a']},'c':c})

    def test_hair_color_aid_does_not_add_disconnected_gold_background(self):
        rgb=np.full((20,20,3),100,np.uint8)
        rgb[8:12,2:10]=[120,80,40]
        rgb[8:12,10:12]=[112,106,100]
        rgb[2:4,15:18]=[120,80,40]
        mask=np.zeros((20,20),np.uint8);mask[8:12,2:4]=255
        region={'polygons':[[[0,0],[1,0],[1,1],[0,1]]],
                'weak_rgb_differences':[4,2,10],'strong_rgb_differences':[10,8,22]}
        result=extend_hair(mask.copy(),[region],rgb)
        self.assertEqual(result[9,8],255);self.assertEqual(result[9,10],128)
        self.assertEqual(result[2,16],0);self.assertEqual(result[15,15],0)
        with self.assertRaisesRegex(ValueError,'Native RGB'):extend_hair(mask,[region],None)

    def test_import_keeps_object_id_previous_pixels_and_unreviewed_origin(self):
        with fixture() as (root,source,store):
            data=json.loads(store.catalog_path.read_text())
            data['cases'][0].update(split='validation',manual_only=True,vision_assistance_allowed=True)
            store.catalog_path.write_text(json.dumps(data));store.cases['photo-1'].update(data['cases'][0])
            parent=store.save({**reviewed(source),'status':'preannotated_ai','category':'sea'})
            spec={'case_id':'photo-1','object_id':parent['object_id'],'parent_revision':1,
                  'parent_truth_sha256':parent['truth_sha256'],'source_sha256':sha256(source),
                  'native_size':[80,60],'name':'person','extent':'visible person only',
                  'polygons':[[[.2,.2],[.8,.2],[.8,.8],[.2,.8]]],
                  'holes':[],'crop_provenance':{'native_crop':[0,0,80,60],'view_size':[80,60]}}
            guide=root/'fine.json';guide.write_text(json.dumps({'refinement':'dense_visual_crop_traces_v002','objects':[spec]}))
            run(guide,store.catalog_path,root/'preview',store.output,store.reviews_path)
            self.assertEqual(store.revisions('photo-1')[0]['revision'],1)
            result=run(guide,store.catalog_path,root/'import',store.output,store.reviews_path,True)
            row=result['records'][0]['saved']
            self.assertEqual(row['object_id'],parent['object_id']);self.assertEqual(row['revision'],2)
            self.assertEqual(row['status'],'preannotated_ai');self.assertFalse(row['human_verified'])
            self.assertEqual(row['category'],'sea')
            self.assertTrue(row['ai_assisted_reference']);self.assertFalse(row['segmentation_eligible'])
            self.assertEqual(sha256(parent['truth']),parent['truth_sha256'])
            with self.assertRaisesRegex(ValueError,'User revision protected'):check_parent(store,spec)

    def test_even_a_draft_user_change_or_modified_file_is_protected(self):
        with fixture() as (_,source,store):
            row=store.save({**reviewed(source),'status':'preannotated_ai'})
            spec={'case_id':'photo-1','object_id':row['object_id'],'parent_revision':1,
                  'parent_truth_sha256':row['truth_sha256']}
            store.save({**reviewed(source),'status':'draft','object_id':row['object_id']})
            with self.assertRaisesRegex(ValueError,'User revision protected'):check_parent(store,spec)
            latest=store.revisions('photo-1')[0]
            from pathlib import Path
            Path(latest['truth']).write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError,'mask changed'):check_parent(store,spec)

    def test_import_refuses_a_newer_user_occlusion_dependency_before_any_revision(self):
        with fixture() as (root,source,store):
            data=json.loads(store.catalog_path.read_text())
            data['cases'][0].update(split='validation',manual_only=True,vision_assistance_allowed=True)
            store.catalog_path.write_text(json.dumps(data));store.cases['photo-1'].update(data['cases'][0])
            parent=store.save({**reviewed(source),'status':'preannotated_ai'})
            dep=store.save(reviewed(source))
            spec={'case_id':'photo-1','object_id':parent['object_id'],'parent_revision':1,
                  'parent_truth_sha256':parent['truth_sha256'],'source_sha256':sha256(source),
                  'native_size':[80,60],'name':'region','extent':'visible region',
                  'polygons':[[[.1,.1],[.9,.1],[.9,.9],[.1,.9]]],
                  'crop_provenance':{'native_crop':[0,0,80,60],'view_size':[80,60]}}
            dependency={'case_id':'photo-1','object_id':dep['object_id'],'native_size':[80,60],
                        'expected_revision':1,'existing_mask':{'path':dep['truth'],'sha256':dep['truth_sha256']}}
            guide=root/'dependent.json';guide.write_text(json.dumps({'refinement':'scene','objects':[spec],'dependencies':[dependency]}))
            store.save({**reviewed(source),'object_id':dep['object_id']})
            before={str(p) for p in store.output.glob('*/annotation.json')}
            with self.assertRaisesRegex(ValueError,'occlusion dependency'):
                run(guide,store.catalog_path,root/'attempt',store.output,store.reviews_path,True)
            self.assertEqual(before,{str(p) for p in store.output.glob('*/annotation.json')})


if __name__=='__main__':unittest.main()
