"""Execute explicit AI-authored prompts; outputs remain excluded from human truth."""
import argparse
import datetime
import json
from pathlib import Path
import time
import uuid

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import Sam21, read_rgb, sha256, write_json, connected
from segmentation_annotation import rasterize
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


def crop_coordinates(size, crop, points, box):
    values = np.asarray(crop, dtype=float)
    if (values.shape != (4,) or not np.isfinite(values).all() or
            np.any(values < 0) or np.any(values > 1) or
            values[0] >= values[2] or values[1] >= values[3]):
        raise ValueError('Invalid normalized crop')
    frame = (values*np.array([*size, *size])).astype(int)
    span = frame[2:]-frame[:2]
    if np.any(span < 2) or np.prod(span) > 8_000_000:
        raise ValueError('Crop outside the pixel budget')
    coordinates = np.asarray(points)*np.asarray(size)-frame[:2]
    if (coordinates.ndim!=2 or coordinates.shape[1]!=2 or not np.isfinite(coordinates).all()
            or np.any(coordinates < 0) or np.any(coordinates >= span)):
        raise ValueError('Prompt outside crop')
    rectangle = np.asarray(box)*np.array([*size, *size])-np.tile(frame[:2], 2)
    if (not np.isfinite(rectangle).all() or np.any(rectangle[:2] < 0)
            or np.any(rectangle[2:] > span) or np.any(rectangle[2:] <= rectangle[:2])):
        raise ValueError('Target box outside crop')
    return tuple(int(x) for x in frame), coordinates/span, rectangle


def apply_mask_edits(parent, entries, retain=None):
    edited,_,_=rasterize(parent.size,entries,parent)
    if retain:
        frame=retain['frame'];x0,y0,x1,y1=frame
        if not (0<=x0<x1<=parent.width and 0<=y0<y1<=parent.height
                and (x1-x0)*(y1-y0)<=8_000_000):raise ValueError('Invalid component frame')
        x,y=retain['seed'];x-=x0;y-=y0
        crop=np.array(edited.crop(frame))==255
        if not (0<=x<crop.shape[1] and 0<=y<crop.shape[0]) or not crop[y,x]:
            raise ValueError('Component seed is not foreground')
        component=connected(crop,[(x,y)])
        edited=Image.new('L',parent.size,0)
        edited.paste(Image.fromarray(component.astype(np.uint8)*255),(x0,y0))
    return np.array(edited)==255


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
        source_sha = sha256(case['image'])
        width,height=provenance['oriented_source_size']
        if width*height>40_000_000:raise ValueError('Source outside the annotation pixel budget')
        preview_size=(rgb.shape[1],rgb.shape[0])
        native_rgb = None;prepared_global = False
        if any(obj.get('method','sam') in {'sam','sam_crop'} for obj in scene['objects']):
            if model is None: model = Sam21(checkpoint, 8)
        masks_by_name={};mask_paths_by_name={};objects=[];failures=[]
        existing={r['object_id']:r for r in store.revisions(case['id'])}
        for row in existing.values():
            with Image.open(row['truth']) as image:
                masks_by_name[row['name']]=np.array(image.resize(preview_size,Image.Resampling.NEAREST))==255
            mask_paths_by_name[row['name']]=row['truth']
        pending_names={obj['name'] for obj in scene['objects']}
        for obj in scene['objects']:
            pending_names.discard(obj['name'])
            revise=obj.get('revise_object_id')
            if revise and (revise not in existing or existing[revise].get('status')!='preannotated_ai'):
                raise ValueError('Only an explicitly identified AI draft may be revised')
            # A failed revision must not silently leave its old mask available
            # to complements or exclusions later in the same batch.
            if revise:
                masks_by_name.pop(existing[revise]['name'],None)
                mask_paths_by_name.pop(existing[revise]['name'],None)
            tick=time.perf_counter();method=obj.get('method','sam');scores=None;selected=None
            if method == 'polygon':
                mask=polygon_mask((width,height),obj['polygon'])
            elif method == 'complement':
                mask=np.ones((height,width),bool)
            elif method == 'mask_edit':
                parent=existing.get(obj.get('parent_object_id') or revise)
                if not parent or parent['status']!='preannotated_ai':
                    raise ValueError('Only an AI draft may supply an edit parent')
                if parent['truth_sha256']!=obj['parent_mask_sha256'] or sha256(parent['truth'])!=parent['truth_sha256']:
                    raise ValueError('Edit parent changed')
                with Image.open(parent['truth']) as image:
                    if image.size!=(width,height):raise ValueError('Edit parent grid differs')
                    mask=apply_mask_edits(image,obj['edits'],obj.get('retain_component'))
            elif method == 'sam_crop':
                if native_rgb is None: native_rgb,_ = read_rgb(case['image'],100_000)
                native_size = (native_rgb.shape[1],native_rgb.shape[0])
                frame,points,rectangle = crop_coordinates(native_size,obj['crop'],obj['points'],obj['box'])
                x0,y0,x1,y1 = frame;patch = native_rgb[y0:y1,x0:x1]
                model.prepare(patch);prepared_global = False
                with model.torch.inference_mode():
                    predictions,scores,_ = model.predictor.predict(
                        point_coords=points*np.array([x1-x0,y1-y0]),
                        point_labels=np.array(obj['labels']),box=rectangle,multimask_output=True)
                selected=choose_candidate(predictions,scores,points,obj['labels'],obj.get('crop_max_fraction',.8))
                if selected is None:
                    failures.append({'name':obj['name'],'reason':'No bounded crop candidate satisfies prompts'});continue
                full=Image.new('L',native_size,0)
                full.paste(Image.fromarray(predictions[selected].astype(np.uint8)*255),(x0,y0))
                mask=np.array(full)==255
            else:
                if not prepared_global:model.prepare(rgb);prepared_global=True
                options={}
                if obj.get('box'): options['box']=np.array(obj['box'])*[*preview_size,*preview_size]
                with model.torch.inference_mode():
                    predictions,scores,_=model.predictor.predict(point_coords=np.array(obj['points'])*preview_size,
                        point_labels=np.array(obj['labels']),multimask_output=True,**options)
                selected=choose_candidate(predictions,scores,obj['points'],obj['labels'],obj.get('max_fraction',.95))
                if selected is None:
                    failures.append({'name':obj['name'],'reason':'No nonempty bounded candidate satisfies prompts'});continue
                mask=np.array(Image.fromarray(predictions[selected].astype(np.uint8)*255).resize(
                    (width,height),Image.Resampling.NEAREST))==255
            missing=[name for name in obj.get('subtract',[]) if name not in mask_paths_by_name or name in pending_names]
            if missing:
                failures.append({'name':obj['name'],'reason':'Missing exclusion masks','missing':missing});continue
            for name in obj.get('subtract',[]):
                with Image.open(mask_paths_by_name[name]) as excluded:
                    if excluded.size!=(width,height):raise ValueError('Exclusion source grid differs')
                    mask &= np.array(excluded)!=255
            if not mask.any():
                failures.append({'name':obj['name'],'reason':'Empty after exclusions'});continue
            diagnostic=np.array(Image.fromarray(mask).resize(preview_size,Image.Resampling.NEAREST))
            if obj['category']=='climbing_hold' and any(
                    (diagnostic & old).sum()/max(1,(diagnostic | old).sum()) > .9
                    for name,old in masks_by_name.items() if name.startswith('Prise ')
                    and not (revise and name==existing[revise]['name'])):
                failures.append({'name':obj['name'],'reason':'Near-duplicate proposal, not counted twice'});continue
            masks_by_name[obj['name']]=diagnostic
            folder=proposals/uuid.uuid4().hex;folder.mkdir()
            Image.fromarray(mask.astype(np.uint8)*255).save(folder/'prediction-analysis.png')
            preparation={'actor':'Codex','human_verified':False,'semantic_detector_used':False,
                'method':method,'name':obj['name'],'proposed_category':obj['category'],
                'extent':obj['extent'],'guidance':obj,'subtracted_object_names':obj.get('subtract',[]),
                'notes':scene.get('notes',[]),'source_plan_sha256':sha256(plan),
                'mask_composition_grid':[width,height],
                'boundary_resolution_warning':('Local inference composed in original pixel grid; human boundary review still required'
                    if method=='sam_crop' else 'AI-authored pixel edits on an identified parent; no new model inference or human approval'
                    if method=='mask_edit' else 'Full-image SAM input is a <=1024 proxy; polygons and complements are AI drafts, not human truth')}
            if method=='sam_crop':preparation['native_crop_xyxy']=list(frame)
            if method=='mask_edit':
                preparation['parent_mask_sha256']=parent['truth_sha256']
                parent_preparation=(parent.get('seed') or {}).get('ai_preparation') or {}
                if parent_preparation.get('native_crop_xyxy'):
                    preparation['native_crop_xyxy']=parent_preparation['native_crop_xyxy']
            record={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
                'origin':'AI preannotation proposal, not manual ground truth','source_sha256':source_sha,
                'model_sha256':expected_sha if method in {'sam','sam_crop'} else None,'target':obj['name'],
                'analysis_size':[width,height],'source_size':provenance['oriented_source_size'],
                'prediction_sha256':sha256(folder/'prediction-analysis.png'),
                'ai_preparation':preparation,'model':model.metadata if method in {'sam','sam_crop'} else None,
                'scores':scores.tolist() if scores is not None else None,'selected_index':selected,
                'duration_ms':(time.perf_counter()-tick)*1000,'tool_sha256':sha256(__file__)}
            write_json(folder/'review.json',record)
            store.proposals[folder.name]=(folder/'review.json',record)
            points=obj.get('points',[]);labels=obj.get('labels',[])
            entries=[{'kind':'click','points':[point],'label':label} for point,label in zip(points,labels)]
            row=store.save({'case_id':case['id'],'object_id':revise,'source_sha256':source_sha,'name':obj['name'],
                'category':obj['category'],'extent':obj['extent'],'difficulty':obj.get('difficulty','occlusion'),
                'status':'preannotated_ai','entries':entries,'seed_id':folder.name})
            mask_paths_by_name[obj['name']]=row['truth']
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
