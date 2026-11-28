"""Local branch refinement from an explicit immutable user-revision snapshot."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image

from click_segmentation import read_rgb,sha256,write_json
from scene_annotation_masks import refine_branch_edits
from segmentation_training_corpus import CorpusStore


def run(snapshot_path,baseline_path,catalog,output,reviews,drafts,import_drafts=False):
    parents=json.loads(snapshot_path.read_text(encoding='utf-8'))
    baseline=json.loads(baseline_path.read_text(encoding='utf-8'))['records']
    store=CorpusStore(catalog,output,reviews)
    records=[]
    def check_parents():
        for parent in parents:
            current=next(r for r in store.revisions(parent['case_id']) if r['object_id']==parent['object_id'])
            if (current['revision']!=parent['revision'] or current['truth_sha256']!=parent['truth_sha256']
                    or sha256(parent['truth'])!=parent['truth_sha256']):
                raise ValueError('User annotation changed; rebuild the explicit snapshot')
    check_parents()
    # Prepare every proposal before writing any revision.
    for case_id in sorted({p['case_id'] for p in parents}):
        case=store.cases[case_id]
        if case['split']=='test' or not case.get('vision_assistance_allowed'):
            raise ValueError('Visual assistance is not allowed for this case')
        pair={p['category']:p for p in parents if p['case_id']==case_id}
        if set(pair)!={'sky','tree'}:raise ValueError('One sky/tree pair required')
        rgb,_=read_rgb(case['image'],100000)
        if any(sha256(case['image'])!=p['source_sha256'] for p in pair.values()):
            raise ValueError('Source changed')
        arrays={};old={}
        for key,parent in pair.items():
            with Image.open(parent['truth']) as im:arrays[key]=np.array(im)
            original=next(r for r in baseline if r['object_id']==parent['object_id'])
            if sha256(original['mask'])!=original['mask_sha256']:raise ValueError('Baseline changed')
            with Image.open(original['mask']) as im:old[key]=np.array(im)
        # The explicit campaign policy gives sky edits precedence where both
        # guides disagree; refuse silently applying it to other save orders.
        if pair['sky']['created_utc']<pair['tree']['created_utc']:
            raise ValueError('Sky must be the latest correction for this policy')
        tree,sky,region=refine_branch_edits(rgb,arrays['tree'],arrays['sky'],old['tree'],old['sky'])
        for key,mask in [('tree',tree),('sky',sky)]:
            parent=pair[key]
            token=hashlib.sha256((sha256(snapshot_path)+'|branch-edit-v1|'+parent['object_id']).encode()).hexdigest()[:32]
            folder=drafts/token;folder.mkdir(parents=True,exist_ok=False)
            path=folder/'prediction-analysis.png';Image.fromarray(mask).save(path)
            prep={'method':'codex_visual_native_v001','refinement':'local_branch_user_edit_refinement_v001',
                'candidate_model_used':False,'image_generation_used':False,'is_human_reference':False,
                'parent_revision':parent['revision'],'parent_truth_sha256':parent['truth_sha256'],
                'user_snapshot_sha256':sha256(snapshot_path),'baseline_sha256':sha256(baseline_path),
                'tool_sha256':sha256(__file__),'algorithm_sha256':sha256(Path(__file__).with_name('scene_annotation_masks.py')),
                'parameters':{'edit_halo_px':12,'reference_radius_px':24,'reference_blur_px':6,
                              'strong_ratio':.60,'weak_ratio':.82,'strong_delta':8,'weak_delta':4},
                'policy':'Only user-edit neighbourhoods refined; latest sky edits win disagreements. Outside those regions only pair synchronization occurs.',
                'human_validation_inherited':False}
            review={'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
                'source_sha256':parent['source_sha256'],'prediction_sha256':sha256(path),
                'analysis_size':list(Image.fromarray(mask).size),'model_sha256':None,
                'target':parent['name'],'ai_preparation':prep}
            write_json(folder/'review.json',review)
            for name,values in [('previous',arrays[key]),('new',mask)]:
                im=Image.fromarray(rgb);im.thumbnail((1400,1100))
                labels=np.asarray(Image.fromarray(values).resize(im.size,Image.Resampling.NEAREST))
                overlay=np.array(im,dtype=np.float32)
                for label,color in [(255,[0,210,235]),(128,[245,164,54])]:
                    use=labels==label;overlay[use]=.6*overlay[use]+.4*np.array(color)
                Image.fromarray(overlay.astype(np.uint8)).save(folder/(name+'.jpg'),quality=95)
            records.append({'case_id':case_id,'object_id':parent['object_id'],'seed_id':token,
                'mask':str(path.resolve()),'mask_sha256':sha256(path),'parent_revision':parent['revision'],
                'parent_truth_sha256':parent['truth_sha256'],'category':key,
                'refinement_region_pixels':int(region.sum()),
                'changed_pixels':int(np.count_nonzero(mask!=arrays[key])),
                'uncertain_pixels':int(np.count_nonzero(mask==128)),
                'outside_region_changed':int(np.count_nonzero(mask[~region]!=arrays[key][~region])),
                'saved':None,'preparation':prep})
    check_parents()
    if import_drafts:
        for row in records:
            parent=next(p for p in parents if p['object_id']==row['object_id'])
            current=next(p for p in store.revisions(row['case_id']) if p['object_id']==row['object_id'])
            if current['revision']!=parent['revision'] or sha256(current['truth'])!=parent['truth_sha256']:
                raise ValueError('User annotation changed before save')
            folder=Path(row['mask']).parent
            store.proposals[row['seed_id']]=(folder/'review.json',json.loads((folder/'review.json').read_text(encoding='utf-8')))
            with Image.open(row['mask']) as im:mask=np.asarray(im)
            from preannotate_vision_geometry import foreground_click
            click=foreground_click(mask,parent['points'][0] if parent['points'] else [.5,.5])
            row['saved']=store.save({'case_id':row['case_id'],'object_id':row['object_id'],
                'source_sha256':parent['source_sha256'],'seed_id':row['seed_id'],
                'name':parent['name'],'category':parent['category'],'extent':parent['extent'],
                'status':'preannotated_ai','human_verified':False,'reviewer':'','difficulty':'bord-fin',
                'entries':[{'kind':'click','label':1,'points':[click]}]})
    result={'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'imported':import_drafts,'records':records,'snapshot_sha256':sha256(snapshot_path),
        'note':'New AI proposals, user revisions preserved. No full-mask accuracy inferred from changes.'}
    write_json(drafts/'result.json',result)
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ['snapshot','baseline','catalog','output','reviews','drafts']:
        parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--import-drafts',action='store_true')
    args=parser.parse_args()
    run(args.snapshot,args.baseline,args.catalog,args.output,args.reviews,args.drafts,args.import_drafts)
