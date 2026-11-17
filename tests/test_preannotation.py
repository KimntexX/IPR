"""AI drafts stay outside human truth; prompt selection never uses references."""
import json
import unittest

import numpy as np

from preannotate_requested_scenes import choose_candidate, polygon_mask
from test_segmentation_corpus import fixture, reviewed


class PreannotationTests(unittest.TestCase):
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
