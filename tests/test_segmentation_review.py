from contextlib import contextmanager, nullcontext
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest

import numpy as np
from PIL import Image

from click_segmentation import sha256
from segmentation_review import Review


class FakeModel:
    def __init__(self,*args):
        self.torch=SimpleNamespace(inference_mode=nullcontext)
        self.predictor=self;self.metadata={'runtime':'test double'};self.preparations=0;self.fail=False

    def prepare(self,rgb):
        self.preparations+=1
        if self.fail:raise RuntimeError('controlled encoder failure')
        self.shape=rgb.shape[:2]

    def predict(self,**kwargs):
        self.last_prompt=kwargs
        a=np.zeros(self.shape,np.float32);a[:,:a.shape[1]//2]=1
        masks=np.stack([a,1-a,np.ones_like(a)])
        return masks,np.array([.2,.8,.6]),np.zeros((3,4,4))


# Free memory reported to the review in tests: the machine's must not decide the result.
PLENTY=lambda: 64*1024**3

@contextmanager
def fixture():
    with tempfile.TemporaryDirectory() as directory:
        root=Path(directory).resolve();image=root/'source.png'
        Image.new('RGB',(80,60),'orange').save(image)
        refs=root/'manual'/'object';refs.mkdir(parents=True)
        truth=np.zeros((60,80),np.uint8);truth[:,:40]=255
        Image.fromarray(truth).save(refs/'mask.png')
        (refs/'annotation.json').write_text(json.dumps({'source_sha256':sha256(image)}))
        manifest=root/'manifest.json';manifest.write_text(json.dumps({'cases':[
            {'id':name,'image':str(image),'truth':str(refs/'mask.png'),'split':'development','diagnostic_target':name}
            for name in ['first','second']]}))
        checkpoint=root/'model.pt';checkpoint.write_bytes(b'fake local checkpoint')
        service=Review(manifest,checkpoint,sha256(checkpoint),root/'predictions',FakeModel,PLENTY)
        yield root,service


class ReviewTests(unittest.TestCase):
    def test_low_memory_refuses_the_analysis_before_loading(self):
        with fixture() as (root,s):
            low=Review(s.manifest,s.checkpoint,s.model_sha,root/'low-memory',FakeModel,lambda: 512*1024**2)
            with self.assertRaises(MemoryError):low.prepare('first')
            self.assertIsNone(low.model)

    def test_training_photo_without_truth_is_selectable_but_not_comparable(self):
        with fixture() as (root,s):
            data=json.loads(s.manifest.read_text())
            for case in data['cases']:
                case.pop('truth');case['split']='train'
            s.manifest.write_text(json.dumps(data))
            review=Review(s.manifest,s.checkpoint,s.model_sha,root/'corpus-trials',FakeModel,PLENTY)
            a=review.prepare('first');b=review.predict(a['session'],[[.2,.2]],[1],1)
            self.assertFalse(review.describe()[0]['reference_available'])
            with self.assertRaisesRegex(ValueError,'Aucune référence'):review.compare(a['session'],b['result_id'],0)
            self.assertTrue(Path(review.save(a['session'],b['result_id'],0)['path']).is_file())
    def test_box_and_selected_logits_are_forwarded_and_recorded(self):
        with fixture() as (_,s):
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1,box=[.1,.1,.9,.9])
            np.testing.assert_allclose(s.model.last_prompt['box'],[8,6,72,54],atol=1e-5)
            s.last['logits'][2]=3.5
            c=s.predict(a['session'],[[.2,.2],[.3,.3]],[1,1],2,
                box=[.1,.1,.9,.9],previous_result_id=b['result_id'],previous_index=2)
            np.testing.assert_array_equal(s.model.last_prompt['mask_input'],np.full((1,4,4),3.5))
            data=json.loads(Path(s.save(a['session'],c['result_id'],0)['path']).read_text(encoding='utf-8'))
            self.assertTrue(data['previous_mask_input']);self.assertEqual(data['previous_index'],2)
            self.assertEqual(data['previous_result_id'],b['result_id'])
            self.assertEqual(len(data['history']),2)

    def test_stale_refinement_and_invalid_boxes_are_refused(self):
        with fixture() as (_,s):
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1)
            for box in [[0,0,0,1],[-.1,0,1,1],[0,0,float('nan'),1],[0,1]]:
                with self.assertRaises(ValueError):s.predict(a['session'],[[.2,.2]],[1],2,box=box)
            s.clear(a['session'],2)
            with self.assertRaises(ValueError):s.predict(a['session'],[[.2,.2]],[1],3,
                previous_result_id=b['result_id'],previous_index=0)

    def test_model_is_lazy_and_image_encoding_is_reused(self):
        with fixture() as (_,s):
            self.assertIsNone(s.model)
            first=s.prepare('first');second=s.prepare('second')
            self.assertNotEqual(first['session'],second['session'])
            self.assertTrue(second['cache_reused']);self.assertEqual(s.model.preparations,1)

    def test_predict_does_not_read_ground_truth_or_use_it_to_rank(self):
        with fixture() as (_,s):
            s.cases['first']['truth']='missing-reference.png'
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1)
            self.assertEqual(b['suggested_index'],1)
            self.assertIsNone(s.ref)
            with self.assertRaises(FileNotFoundError):s.compare(a['session'],b['result_id'],0)

    def test_stale_results_and_sessions_are_rejected(self):
        with fixture() as (_,s):
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1)
            s.predict(a['session'],[[.2,.2],[.7,.7]],[1,0],2)
            with self.assertRaises(ValueError):s.save(a['session'],b['result_id'],0)
            s.prepare('second')
            with self.assertRaises(ValueError):s.predict(a['session'],[[.2,.2]],[1],1)

    def test_prediction_save_never_changes_manual_references(self):
        with fixture() as (root,s):
            before=sha256(root/'manual/object/mask.png')
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1)
            c=s.compare(a['session'],b['result_id'],0)
            self.assertEqual(c['metrics']['iou'],1)
            path=Path(s.save(a['session'],b['result_id'],0)['path'])
            record=json.loads(path.read_text(encoding='utf-8'))
            self.assertTrue(record['reference_revealed'])
            self.assertEqual(record['origin'],'model_prediction_review_not_manual_ground_truth')
            self.assertEqual(before,sha256(root/'manual/object/mask.png'))
            self.assertTrue(path.is_relative_to(root/'predictions'))

    def test_reference_revelation_survives_additional_clicks(self):
        with fixture() as (_,s):
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1)
            s.compare(a['session'],b['result_id'],0)
            b=s.predict(a['session'],[[.2,.2],[.7,.7]],[1,0],2)
            r=json.loads(Path(s.save(a['session'],b['result_id'],0)['path']).read_text(encoding='utf-8'))
            self.assertTrue(r['reference_revealed'])

    def test_prediction_outputs_cannot_be_written_into_manual_store(self):
        with fixture() as (root,s):
            with self.assertRaises(ValueError):
                Review(s.manifest,s.checkpoint,s.model_sha,root/'manual/results',FakeModel)

    def test_bad_model_hash_and_reserve_are_refused(self):
        with fixture() as (root,s):
            with self.assertRaises(ValueError):Review(s.manifest,s.checkpoint,'wrong',root/'out',FakeModel)
            data=json.loads(s.manifest.read_text());data['cases'][0]['split']='reserve';s.manifest.write_text(json.dumps(data))
            with self.assertRaises(ValueError):Review(s.manifest,s.checkpoint,s.model_sha,root/'out',FakeModel)

    def test_failed_encoder_never_reuses_an_invalid_cache(self):
        with fixture() as (root,s):
            s.prepare('first')
            other=root/'other.png';Image.new('RGB',(80,60),'blue').save(other)
            s.cases['second']['image']=str(other);s.cases['second']['truth']='not-yet-annotated.png'
            s.model.fail=True
            with self.assertRaises(RuntimeError):s.prepare('second')
            self.assertIsNone(s.session)
            s.model.fail=False;a=s.prepare('first')
            self.assertFalse(a['cache_reused']);self.assertEqual(s.model.preparations,3)

    def test_invalid_points_and_selection(self):
        with fixture() as (_,s):
            a=s.prepare('first')
            for p,l in [([[1,.2]],[1]),([[.2,.2]],[0]),([[.2,.2]]*33,[1]*33)]:
                with self.assertRaises(ValueError):s.predict(a['session'],p,l,1)
            b=s.predict(a['session'],[[.2,.2]],[1],1)
            with self.assertRaises(ValueError):s.compare(a['session'],b['result_id'],99)

    def test_clear_and_out_of_order_requests_cannot_restore_an_old_prediction(self):
        with fixture() as (_,s):
            a=s.prepare('first');b=s.predict(a['session'],[[.2,.2]],[1],1)
            s.clear(a['session'],3)
            with self.assertRaises(ValueError):s.predict(a['session'],[[.2,.2]],[1],2)
            with self.assertRaises(ValueError):s.save(a['session'],b['result_id'],0)
            self.assertIsNone(s.last)


if __name__=='__main__':unittest.main()
