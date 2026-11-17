"""Execute explicit AI-authored prompts; outputs remain excluded from human truth."""
import argparse
import datetime
import json
from pathlib import Path
import time
import uuid

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import Sam21, read_rgb, sha256, write_json
from segmentation_training_corpus import CorpusStore


def choose_candidate(masks, scores, points, labels, max_fraction):
    masks = np.asarray(masks, bool);scores = np.asarray(scores)
    if masks.ndim != 3 or len(masks) != len(scores) or not np.isfinite(scores).all():
        raise ValueError('Invalid model output')
    pixels = (np.asarray(points)*[masks.shape[2], masks.shape[1]]).astype(int)
    accepted = []
    for index, mask in enumerate(masks):
        if not 4 <= mask.sum() <= mask.size*max_fraction: continue
        if all(bool(mask[y,x]) == bool(label) for (x,y),label in zip(pixels,labels)):
            accepted.append(index)
    return max(accepted, key=lambda index: scores[index]) if accepted else None


def polygon_mask(size, points):
    image = Image.new('L', size, 0)
    ImageDraw.Draw(image).polygon([(x*size[0],y*size[1]) for x,y in points], fill=255)
    return np.array(image) == 255


def run(plan, catalog, output, reviews, checkpoint, expected_sha):
    if sha256(checkpoint) != expected_sha: raise ValueError('Wrong model fingerprint')
    proposals = reviews/('ai-request-v001-'+datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ'))
    proposals.mkdir(exist_ok=False)
    store = CorpusStore(catalog, output, reviews)
    cases = {Path(case['image']).stem:case for case in store.cases.values()}
    data = json.loads(plan.read_text(encoding='utf-8'));model = None;results=[]
    for scene in data['cases']:
        case = cases[scene['scene']]
        if case['split'] not in {'train','validation'}: raise ValueError('AI batch refuses the final test')
        rgb, provenance = read_rgb(case['image'], 1024)
        source_sha = sha256(case['image']);height,width=rgb.shape[:2]
        if any(obj.get('method','sam') == 'sam' for obj in scene['objects']):
            if model is None: model = Sam21(checkpoint, 8)
            model.prepare(rgb)
        masks_by_name={};objects=[];failures=[]
        existing={r['object_id']:r for r in store.revisions(case['id'])}
        for row in existing.values():
            with Image.open(row['truth']) as image:
                masks_by_name[row['name']]=np.array(image.resize((width,height),Image.Resampling.NEAREST))==255
        for obj in scene['objects']:
            revise=obj.get('revise_object_id')
            if revise and (revise not in existing or existing[revise].get('status')!='preannotated_ai'):
                raise ValueError('Only an explicitly identified AI draft may be revised')
            tick=time.perf_counter();method=obj.get('method','sam');scores=None;selected=None
            if method == 'polygon':
                mask=polygon_mask((width,height),obj['polygon'])
            elif method == 'complement':
                mask=np.ones((height,width),bool)
            else:
                options={}
                if obj.get('box'): options['box']=np.array(obj['box'])*[width,height,width,height]
                with model.torch.inference_mode():
                    predictions,scores,_=model.predictor.predict(point_coords=np.array(obj['points'])*[width,height],
                        point_labels=np.array(obj['labels']),multimask_output=True,**options)
                selected=choose_candidate(predictions,scores,obj['points'],obj['labels'],obj.get('max_fraction',.95))
                if selected is None:
                    failures.append({'name':obj['name'],'reason':'No nonempty bounded candidate satisfies prompts'});continue
                mask=predictions[selected].astype(bool)
            missing=[name for name in obj.get('subtract',[]) if name not in masks_by_name]
            if missing:
                failures.append({'name':obj['name'],'reason':'Missing exclusion masks','missing':missing});continue
            for name in obj.get('subtract',[]): mask &= ~masks_by_name[name]
            if not mask.any():
                failures.append({'name':obj['name'],'reason':'Empty after exclusions'});continue
            if obj['category']=='climbing_hold' and any(
                    (mask & old).sum()/max(1,(mask | old).sum()) > .9
                    for name,old in masks_by_name.items() if name.startswith('Prise ')):
                failures.append({'name':obj['name'],'reason':'Near-duplicate proposal, not counted twice'});continue
            masks_by_name[obj['name']]=mask
            folder=proposals/uuid.uuid4().hex;folder.mkdir()
            Image.fromarray(mask.astype(np.uint8)*255).save(folder/'prediction-analysis.png')
            preparation={'actor':'Codex','human_verified':False,'semantic_detector_used':False,
                'method':method,'name':obj['name'],'proposed_category':obj['category'],
                'extent':obj['extent'],'guidance':obj,'subtracted_object_names':obj.get('subtract',[]),
                'notes':scene.get('notes',[]),'source_plan_sha256':sha256(plan),
                'boundary_resolution_warning':'Mask inferred/drawn at <=1024 pixels; original-definition contours need human review'}
            record={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
                'origin':'AI preannotation proposal, not manual ground truth','source_sha256':source_sha,
                'model_sha256':expected_sha if method=='sam' else None,'target':obj['name'],
                'analysis_size':[width,height],'source_size':provenance['oriented_source_size'],
                'prediction_sha256':sha256(folder/'prediction-analysis.png'),
                'ai_preparation':preparation,'model':model.metadata if method=='sam' else None,
                'scores':scores.tolist() if scores is not None else None,'selected_index':selected,
                'duration_ms':(time.perf_counter()-tick)*1000,'tool_sha256':sha256(__file__)}
            write_json(folder/'review.json',record)
            store.proposals[folder.name]=(folder/'review.json',record)
            points=obj.get('points',[]);labels=obj.get('labels',[])
            entries=[{'kind':'click','points':[point],'label':label} for point,label in zip(points,labels)]
            row=store.save({'case_id':case['id'],'object_id':revise,'source_sha256':source_sha,'name':obj['name'],
                'category':obj['category'],'extent':obj['extent'],'difficulty':obj.get('difficulty','occlusion'),
                'status':'preannotated_ai','entries':entries,'seed_id':folder.name})
            objects.append({'object_id':row['object_id'],'name':obj['name'],'category':obj['category'],
                'truth_sha256':row['truth_sha256'],'mask_path':row['truth'],'seed_id':folder.name,
                'status':row['status'],'human_verified':row['human_verified'],'bbox':row['bbox_xyxy_exclusive']})
        results.append({'scene':scene['scene'],'case_id':case['id'],'source_sha256':source_sha,
            'objects':objects,'failures':failures,'coverage':'partial AI proposal; no exhaustive category certified',
            'notes':scene.get('notes',[])})
        print(scene['scene'],len(objects),'AI masks;',len(failures),'omissions/duplicates to inspect',flush=True)
    result=output/('ai-batch-v001-'+datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ')+'.json')
    write_json(result,{'schema_version':1,'plan_sha256':sha256(plan),'catalog_sha256':sha256(catalog),
        'all_human_verified':False,'training_started':False,'results':results})
    print('Ledger:',result,flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('plan',type=Path);p.add_argument('catalog',type=Path);p.add_argument('output',type=Path)
    p.add_argument('reviews',type=Path);p.add_argument('checkpoint',type=Path);p.add_argument('model_sha256')
    a=p.parse_args();run(a.plan,a.catalog,a.output,a.reviews,a.checkpoint,a.model_sha256)
