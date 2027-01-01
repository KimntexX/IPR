"""Gallery labels follow latest human review, retaining historical AI provenance."""
import json
from pathlib import Path
import unittest

from segmentation_preannotation_gallery import run
from test_segmentation_corpus import fixture, reviewed


def prepare_ai_history(store, source):
    proposal=store.reviews_path/('a'*32)/'review.json'
    data=json.loads(proposal.read_text(encoding='utf-8'))
    data['ai_preparation']={'method':'sam_crop','notes':['historical preparation']}
    proposal.write_text(json.dumps(data),encoding='utf-8');store.refresh_proposals()
    return store.save({**reviewed(source),'status':'preannotated_ai','seed_id':'a'*32})


def layers(page):
    return json.JSONDecoder().raw_decode(page.split('const layers=',1)[1])[0]


class GalleryTests(unittest.TestCase):
    def test_human_redraw_without_seed_stays_visible_and_overrides_historical_ai_warning(self):
        with fixture() as (root,source,store):
            old=prepare_ai_history(store,source)
            current=store.save({**reviewed(source),'object_id':old['object_id']})
            self.assertIsNone(current['seed'])
            audit=root/'audit.json';audit.write_text(json.dumps({'objects':[{
                'object_id':old['object_id'],'mask_sha256':old['truth_sha256'],
                'visual_review':{'status':'needs_refinement','notes':'old defective contour'}}]}))
            run(store.catalog_path,store.output,root/'gallery',audit)
            page=(root/'gallery/source.html').read_text(encoding='utf-8');row=layers(page)[0]
            self.assertEqual(row['status'],'reviewed')
            self.assertEqual(row['audit_label'],'Relu par test reviewer')
            self.assertEqual(row['method'],'manuel sans proposition')
            self.assertIn('old defective contour',row['audit_notes'])
            self.assertIn('Relecture humaine enregistrée',row['post_notes'])
            self.assertIsNotNone(row['previous_overlay'])
            self.assertNotIn('jamais une validation humaine',page)
            self.assertIn('1 masques dont 1 relus',(root/'gallery/index.html').read_text(encoding='utf-8'))

    def test_corrected_and_manual_group_draft_remain_visible_but_not_counted_as_reviewed(self):
        with fixture() as (root,source,store):
            prepare_ai_history(store,source)
            store.save({**reviewed(source),'name':'corrected','status':'corrected'})
            store.save({**reviewed(source),'name':'grouped example','status':'draft'})
            run(store.catalog_path,store.output,root/'gallery')
            rows={r['name']:r for r in layers((root/'gallery/source.html').read_text(encoding='utf-8'))}
            self.assertEqual(len(rows),3)
            self.assertEqual(rows['corrected']['audit_label'],'Corrigé, en attente de relecture')
            self.assertEqual(rows['grouped example']['audit_label'],'Brouillon, exclu des références')
            self.assertIn('3 masques dont 0 relus',(root/'gallery/index.html').read_text(encoding='utf-8'))

    def test_inconsistent_review_flag_is_not_presented_as_human_approval(self):
        for invalid in [{'human_verified':False},{'segmentation_eligible':None},{'reviewer':''}]:
            with self.subTest(invalid=invalid), fixture() as (root,source,store):
                old=prepare_ai_history(store,source)
                row=store.save({**reviewed(source),'object_id':old['object_id']})
                path=Path(row['truth']).parent/'annotation.json';row.update(invalid)
                path.write_text(json.dumps(row),encoding='utf-8')
                run(store.catalog_path,store.output,root/'gallery')
                item=layers((root/'gallery/source.html').read_text(encoding='utf-8'))[0]
                self.assertEqual(item['audit_label'],'État de relecture incohérent')
                self.assertIn('1 masques dont 0 relus',(root/'gallery/index.html').read_text(encoding='utf-8'))



if __name__=='__main__':unittest.main()
