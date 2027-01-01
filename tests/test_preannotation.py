"""AI drafts stay outside human truth; prompt selection never uses references."""
import json
import struct
import unittest
from unittest.mock import patch
from contextlib import nullcontext
from types import SimpleNamespace

import numpy as np
from PIL import Image

from preannotate_requested_scenes import choose_candidate, polygon_mask, crop_coordinates, apply_mask_edits, run
from requested_segmentation_inventory import canon_header
from register_segmentation_sources import identify_captures
from audit_segmentation_drafts import component_areas
from click_segmentation import sha256
from segmentation_training_corpus import CorpusStore
from test_segmentation_corpus import fixture, reviewed


class PreannotationTests(unittest.TestCase):
    def test_local_mask_edits_preserve_parent_and_open_only_requested_region(self):
        parent=Image.new('L',(100,100),255);before=parent.tobytes()
        result=apply_mask_edits(parent,[{'kind':'polygon','label':0,'points':[[.4,.4],[.6,.4],[.6,.6],[.4,.6]]}])
        self.assertFalse(result[50,50]);self.assertTrue(result[20,20])
        self.assertEqual(parent.tobytes(),before)

    def test_component_selection_removes_disconnected_label_and_refuses_missing_seed(self):
        data=np.zeros((30,30),np.uint8);data[4:10,4:10]=255;data[18:24,4:10]=255
        parent=Image.fromarray(data)
        result=apply_mask_edits(parent,[],{'frame':[0,0,30,30],'seed':[6,6]})
        self.assertEqual(int(result.sum()),36);self.assertFalse(result[20,6])
        with self.assertRaisesRegex(ValueError,'not foreground'):
            apply_mask_edits(parent,[],{'frame':[0,0,30,30],'seed':[15,15]})

    def test_edit_revision_checks_parent_fingerprint_and_never_promotes_human_truth(self):
        for valid_parent in (True,False):
            with self.subTest(valid_parent=valid_parent), fixture() as (root,source,store):
                old=store.save({**reviewed(source),'status':'preannotated_ai'})
                before=sha256(old['truth']);checkpoint=root/'fake.pt';checkpoint.write_bytes(b'no inference')
                plan=root/'edits.json';plan.write_text(json.dumps({'cases':[{'scene':'source','objects':[{
                    'name':old['name'],'category':'person','extent':'visible','method':'mask_edit',
                    'revise_object_id':old['object_id'],'parent_mask_sha256':before if valid_parent else '0'*64,
                    'edits':[{'kind':'polygon','label':0,'points':[[.4,.4],[.6,.4],[.6,.6],[.4,.6]]}]}]}]}))
                if not valid_parent:
                    with self.assertRaisesRegex(ValueError,'Edit parent changed'):
                        run(plan,store.catalog_path,store.output,store.reviews_path,checkpoint,sha256(checkpoint))
                    self.assertEqual(store.revisions('photo-1')[0]['revision'],1)
                else:
                    run(plan,store.catalog_path,store.output,store.reviews_path,checkpoint,sha256(checkpoint))
                    rows=store.revisions('photo-1');self.assertEqual(len(rows),1)
                    row=rows[0];self.assertEqual(row['revision'],2)
                    self.assertFalse(row['human_verified']);self.assertFalse(row['segmentation_eligible'])
                    self.assertEqual(row['seed']['ai_preparation']['parent_mask_sha256'],before)
                    self.assertIsNone(row['seed']['model_sha256'])
                    with Image.open(row['truth']) as mask:
                        self.assertEqual(mask.getpixel((40,30)),0)
                        self.assertEqual(mask.getpixel((20,20)),255)
                self.assertEqual(sha256(old['truth']),before)

    def test_crop_prediction_retains_native_pixels_instead_of_round_trip_through_proxy(self):
        class FakeSam:
            def __init__(self,*args):
                self.torch=SimpleNamespace(inference_mode=nullcontext)
                self.predictor=self;self.metadata={'test_double':True}
            def prepare(self,rgb):self.shape=rgb.shape[:2]
            def predict(self,point_coords,**kwargs):
                masks=np.zeros((3,*self.shape),bool);x,y=point_coords[0].astype(int)
                masks[0,y-1:y+2,x-1:x+2]=True
                return masks,np.array([.9,.5,.1]),None
        with fixture() as (root,source,store):
            Image.new('RGB',(1600,1200),'orange').save(source)
            checkpoint=root/'fake.pt';checkpoint.write_bytes(b'test double only')
            plan=root/'plan.json';plan.write_text(json.dumps({'cases':[{'scene':'source','objects':[
                {'name':'small hold','category':'climbing_hold','extent':'visible','method':'sam_crop',
                 'crop':[.1,.1,.2,.2],'box':[.12,.12,.18,.18],
                 'points':[[.15,.15]],'labels':[1]}]}]}))
            with patch('preannotate_requested_scenes.Sam21',FakeSam):
                run(plan,store.catalog_path,store.output,store.reviews_path,checkpoint,sha256(checkpoint))
            row=store.revisions('photo-1')[0]
            with Image.open(row['truth']) as image:
                self.assertEqual(image.size,(1600,1200))
                self.assertEqual(int((np.array(image)==255).sum()),9)
                self.assertEqual(image.getpixel((240,180)),255)
            self.assertEqual(row['bbox_xyxy_exclusive'],[239,179,242,182])
            self.assertFalse(row['human_verified'])

    def test_component_diagnostic_keeps_disconnected_regions_without_calling_them_objects(self):
        mask=np.zeros((8,8),bool);mask[1:3,1:3]=True;mask[5:7,5:7]=True
        self.assertEqual(component_areas(mask),[4,4])
        self.assertEqual(component_areas(np.zeros((4,4),bool)),[])
        self.assertEqual(component_areas(np.ones((4,4),bool)),[16])
        self.assertEqual(int(mask.sum()),8)

    def test_failed_revision_cannot_supply_old_mask_to_a_dependent_complement(self):
        with fixture() as (root,source,store):
            old=store.save({**reviewed(source),'status':'preannotated_ai'})
            checkpoint=root/'fake.pt';checkpoint.write_bytes(b'no model used')
            plan=root/'plan.json';plan.write_text(json.dumps({'cases':[{'scene':'source','objects':[
                {'name':old['name'],'category':'person','method':'polygon','polygon':[[.1,.1],[.6,.1],[.6,.7]],
                 'extent':'visible','revise_object_id':old['object_id'],'subtract':[old['name']]},
                {'name':'background','category':'unclassified','method':'complement','extent':'relative',
                 'subtract':[old['name']]}]}]}))
            run(plan,store.catalog_path,store.output,store.reviews_path,checkpoint,sha256(checkpoint))
            self.assertEqual(len(store.revisions('photo-1')),1)
            self.assertEqual(store.revisions('photo-1')[0]['revision'],1)
            ledger=json.loads(next(store.output.glob('ai-batch-*.json')).read_text(encoding='utf-8'))
            self.assertEqual(len(ledger['results'][0]['failures']),2)
            self.assertEqual(ledger['results'][0]['objects'],[])

    def test_crop_coordinates_use_full_source_without_orientation_or_origin_shift(self):
        frame,points,box=crop_coordinates((1000,2000),[.1,.2,.4,.5],[[.25,.35]],[.15,.25,.35,.45])
        self.assertEqual(frame,(100,400,400,1000))
        np.testing.assert_allclose(points,[[.5,.5]])
        np.testing.assert_allclose(box,[50,100,250,500])
        for crop in [[.4,.2,.1,.5],[-.1,0,.4,.4],[0,0,float('nan'),1]]:
            with self.assertRaises(ValueError):crop_coordinates((1000,2000),crop,[[.25,.35]],[.15,.25,.35,.45])
        with self.assertRaisesRegex(ValueError,'Prompt outside crop'):
            crop_coordinates((1000,2000),[.1,.2,.4,.5],[[.5,.35]],[.15,.25,.35,.45])
        with self.assertRaisesRegex(ValueError,'Target box outside crop'):
            crop_coordinates((1000,2000),[.1,.2,.4,.5],[[.25,.35]],[0,0,1,1])

    def test_capture_registration_links_renders_but_not_same_second_burst_frames(self):
        base={'camera':'Canon EOS R6 Mark III','date_hint':'2026:08:23 15:03:29','split':'validation'}
        cases=[{**base,'id':'jpeg','image':'6V1A0278.jpg'},
               {**base,'id':'png','image':'6V1A0278.png','raw_source':'6V1A0278.CR3'},
               {**base,'id':'next','image':'6V1A0279.jpg'}]
        families=identify_captures(cases)
        self.assertEqual(len(families),2)
        self.assertEqual(cases[0]['alternative_render_of'],'png')
        self.assertEqual(cases[0]['capture_id'],cases[1]['capture_id'])
        self.assertNotEqual(cases[1]['capture_id'],cases[2]['capture_id'])
        cases[0]['split']='train'
        with self.assertRaisesRegex(ValueError,'crosses datasets'):identify_captures(cases)

    def test_explicit_ai_revision_preserves_old_mask_without_duplicate_instance(self):
        with fixture() as (root,source,store):
            old=store.save({**reviewed(source),'status':'preannotated_ai'})
            before=sha256(old['truth']);checkpoint=root/'fake.pt';checkpoint.write_bytes(b'no model used')
            plan=root/'plan.json';plan.write_text(json.dumps({'cases':[{'scene':'source','objects':[{
                'name':'rectangle','category':'person','method':'polygon','polygon':[[.1,.1],[.6,.1],[.6,.7],[.1,.7]],
                'extent':'visible rectangle','revise_object_id':old['object_id']}]}]}))
            run(plan,store.catalog_path,store.output,store.reviews_path,checkpoint,sha256(checkpoint))
            rows=store.revisions('photo-1')
            self.assertEqual(len(rows),1);self.assertEqual(rows[0]['revision'],2)
            self.assertEqual(before,sha256(old['truth']));self.assertFalse(rows[0]['human_verified'])

    def test_human_reviewed_annotation_cannot_be_revised_by_ai(self):
        with fixture() as (root,source,store):
            old=store.save(reviewed(source));before=sha256(old['truth'])
            checkpoint=root/'fake.pt';checkpoint.write_bytes(b'no model used')
            plan=root/'plan.json';plan.write_text(json.dumps({'cases':[{'scene':'source','objects':[{
                'name':'rectangle','category':'person','method':'polygon','polygon':[[.1,.1],[.6,.1],[.6,.7]],
                'extent':'visible rectangle','revise_object_id':old['object_id']}]}]}))
            with self.assertRaisesRegex(ValueError,'Only an explicitly'):
                run(plan,store.catalog_path,store.output,store.reviews_path,checkpoint,sha256(checkpoint))
            self.assertEqual(store.revisions('photo-1')[0]['revision'],1)
            self.assertEqual(before,sha256(old['truth']))

    def test_capture_variants_share_one_count_and_cannot_cross_splits(self):
        with fixture() as (root,_,store):
            data=json.loads(store.catalog_path.read_text())
            data['cases'][0]['capture_id']='capture-a'
            data['cases'].append({**data['cases'][0],'id':'variant','alternative_render_of':'photo-1'})
            store.catalog_path.write_text(json.dumps(data))
            same=CorpusStore(store.catalog_path,root/'variants',store.reviews_path)
            self.assertEqual(same.coverage()['counts']['train']['captures_available'],1)
            data['cases'][1].update(split='validation',leakage_group='another-day')
            store.catalog_path.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError,'même prise'):
                CorpusStore(store.catalog_path,root/'bad-variants',store.reviews_path)

    def test_canon_tiff_metadata_has_bounded_ascii_and_correct_orientation(self):
        model=b'Canon EOS R6 Mark III\0';date=b'2026:08:23 15:03:29\0'
        offset=8+2+3*12+4
        tiff=b'II'+struct.pack('<HIH',42,8,3)
        tiff+=struct.pack('<HHII',272,2,len(model),offset)
        tiff+=struct.pack('<HHII',274,3,1,6)
        tiff+=struct.pack('<HHII',306,2,len(date),offset+len(model))
        tiff+=b'\0'*4+model+date
        result=canon_header(b'\0\0\0\0CMT1'+tiff)
        self.assertEqual(result['camera'],'Canon EOS R6 Mark III');self.assertEqual(result['orientation'],6)
        self.assertEqual(result['taken'],'2026:08:23 15:03:29')
        with self.assertRaises(ValueError):canon_header(b'not Canon metadata')
        with self.assertRaisesRegex(ValueError,'Truncated TIFF'):
            canon_header(b'CMT1II')
        with self.assertRaisesRegex(ValueError,'Invalid TIFF directory'):
            canon_header(b'CMT1II'+struct.pack('<HI',42,1_000_000))
        with self.assertRaisesRegex(ValueError,'Truncated TIFF directory'):
            canon_header(b'CMT1'+tiff[:20])

    def test_ai_status_cannot_claim_human_approval_or_export(self):
        with fixture() as (_,source,store):
            row=store.save({**reviewed(source),'status':'preannotated_ai','human_verified':True})
            self.assertFalse(row['human_verified']);self.assertFalse(row['completed'])
            self.assertFalse(row['segmentation_eligible']);self.assertIsNone(row['reviewer'])
            with self.assertRaisesRegex(ValueError,'Aucun masque'):store.corpus_export()

    def test_animal_inventory_covers_dog_subcategory_and_still_requires_review(self):
        with fixture() as (_,source,store):
            row=store.save({**reviewed(source),'category':'dog','status':'preannotated_ai'})
            payload={'reviewer':'test','confirmed':True,'exhaustive_categories':['animal'],'main_subject_ids':[]}
            with self.assertRaisesRegex(ValueError,'non relu'):store.photo_review('photo-1',payload)
            store.save({**reviewed(source),'category':'dog','object_id':row['object_id']})
            store.photo_review('photo-1',payload)
            result=json.loads(store.corpus_export().read_text(encoding='utf-8'))['objects'][0]
            self.assertEqual(result['category_parent'],'animal');self.assertTrue(result['detection_eligible'])

    def test_candidate_rejects_unbounded_mask_and_obeys_positive_negative_prompts(self):
        masks=np.zeros((3,20,20),bool);masks[0]=True;masks[1,2:8,2:8]=True;masks[2,2:8,2:8]=True
        self.assertEqual(choose_candidate(masks,[.99,.8,.7],[[.2,.2],[.8,.8]],[1,0],.5),1)
        self.assertIsNone(choose_candidate(masks,[.99,.8,.7],[[.8,.8]],[1],.5))

    def test_no_candidate_is_not_replaced_with_a_fake_empty_truth(self):
        self.assertIsNone(choose_candidate(np.zeros((3,20,20),bool),[.9,.8,.7],[[.2,.2]],[1],.5))

    def test_polygon_uses_oriented_image_dimensions(self):
        mask=polygon_mask((80,60),[[.25,.25],[.75,.25],[.75,.75],[.25,.75]])
        self.assertEqual(mask.shape,(60,80));self.assertTrue(mask[30,40]);self.assertFalse(mask[0,0])


if __name__=='__main__':unittest.main()
