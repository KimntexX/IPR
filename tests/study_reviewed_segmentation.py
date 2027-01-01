"""Frozen development diagnostic on reviewed masks; no training, downloads or held-out data."""
import argparse
import datetime
import json
from pathlib import Path
import platform
import time

import numpy as np
from PIL import Image, __version__ as pillow_version

from click_segmentation import Sam21,read_rgb,validate_reference,range_mask,metrics,sha256,write_json
from study_click_refinement import evaluate


def native_iou(prediction, reference):
    prediction=np.asarray(prediction)
    if prediction.ndim!=2 or not prediction.size or not np.isin(prediction,[0,1]).all():raise ValueError('Invalid prediction')
    if reference.ndim!=2 or not np.isin(reference,[0,128,255]).all():raise ValueError('Invalid native reference')
    with Image.fromarray(np.asarray(prediction,dtype=np.uint8)*255) as proxy:
        native=np.array(proxy.resize((reference.shape[1],reference.shape[0]),Image.Resampling.NEAREST))==255
    valid=reference!=128;truth=reference==255
    union=int(((native|truth)&valid).sum());intersection=int(((native&truth)&valid).sum())
    return {'iou':intersection/union if union else None,'intersection_pixels':intersection,'union_pixels':union,
            'valid_pixels':int(valid.sum()),'prediction_resampling':'nearest analysis mask to native grid'}


def prompt_sets(points,labels):
    positives=[i for i,label in enumerate(labels) if label==1]
    if not positives:raise ValueError('A validated positive prompt is required')
    i=positives[0]
    return [('first_positive',[points[i]],[1]),('stored_guides',points,labels)]


def run(plan_path,output):
    plan_path,output=Path(plan_path),Path(output)
    if output.exists():raise FileExistsError(output)
    plan=json.loads(plan_path.read_text(encoding='utf-8'))
    export=Path(plan['reviewed_export']);checkpoint=Path(plan['checkpoint'])
    if sha256(export)!=plan['reviewed_export_sha256']:raise ValueError('Frozen reviewed export changed')
    if sha256(checkpoint)!=plan['checkpoint_sha256']:raise ValueError('Approved checkpoint changed')
    data=json.loads(export.read_text(encoding='utf-8'));objects=data['objects']
    if {r['object_id'] for r in objects}!=set(plan['object_ids']):raise ValueError('Frozen object selection changed')
    if any(r['split'] not in {'train','validation'} for r in objects):raise ValueError('Final test is not allowed in this diagnostic')
    side=plan['max_side'];threads=plan['threads']
    if not 32<=side<=1024 or not 1<=threads<=8:raise ValueError('Bench budget exceeded')
    assets=Path(plan['asset_directory']);assets.mkdir(exist_ok=False)
    import psutil
    if psutil.virtual_memory().available<3*1024**3:raise MemoryError('Need at least 3 GiB free')
    started=time.perf_counter();model=Sam21(checkpoint,threads);load_ms=(time.perf_counter()-started)*1000
    records=[];encodings=[];source_hash=None;completion='complete';error=None
    try:
        for obj in sorted(objects,key=lambda r:(r['source_sha256'],r['object_id'])):
            if time.perf_counter()-started>plan['max_wall_seconds']:raise TimeoutError('Study wall-time budget reached')
            if psutil.Process().memory_info().rss>plan['max_rss_bytes']:raise MemoryError('Study RSS budget reached')
            image=Path(obj['image']);truth_path=Path(obj['truth'])
            if sha256(image)!=obj['source_sha256'] or sha256(truth_path)!=obj['truth_sha256']:
                raise ValueError('Reviewed source or mask changed')
            if source_hash!=obj['source_sha256']:
                source_hash=obj['source_sha256'];rgb,provenance=read_rgb(image,side)
                tick=time.perf_counter();model.prepare(rgb)
                encodings.append({'image_sha256':source_hash,'analysis_size':provenance['analysis_size'],
                                  'prepare_ms':(time.perf_counter()-tick)*1000,**provenance})
                Image.fromarray(rgb).save(assets/(source_hash[:16]+'-source.png'))
            with Image.open(truth_path) as im:
                if list(im.size)!=provenance['oriented_source_size']:raise ValueError('Native truth grid changed')
                original=np.array(im.convert('L'))
                small=np.array(im.resize((rgb.shape[1],rgb.shape[0]),Image.Resampling.NEAREST))
            truth,valid=small==255,small!=128
            for prompt_mode,points,labels in prompt_sets(obj['points'],obj['labels']):
                validate_reference(original,points,labels)
                candidates=None;ranking=None
                for mode in ['luminance','color','combined','sam21_tiny']:
                    tick=time.perf_counter()
                    if mode=='sam21_tiny':
                        with model.torch.inference_mode():
                            candidates,scores,_=model.predictor.predict(
                                point_coords=np.asarray(points)*[rgb.shape[1],rgb.shape[0]],
                                point_labels=np.asarray(labels),multimask_output=True)
                        elapsed=(time.perf_counter()-tick)*1000
                        ranking=evaluate(candidates,scores,truth,valid)
                        mask=candidates[ranking['selected_index']].astype(bool)
                    else:
                        mask=range_mask(rgb,points,labels,mode);elapsed=(time.perf_counter()-tick)*1000
                    proxy_metrics=metrics(mask,truth,valid)
                    native=native_iou(mask,original)
                    filename=obj['object_id']+'-'+prompt_mode+'-'+mode+'.png'
                    with (assets/filename).open('xb') as stream:Image.fromarray(mask.astype(np.uint8)*255).save(stream,format='PNG')
                    records.append({'object_id':obj['object_id'],'name':obj['name'],'category':obj['category'],
                        'reference_revision':obj['revision'],'reference_sha256':obj['truth_sha256'],
                        'source_sha256':source_hash,'capture_id':obj['capture_id'],'leakage_group':obj['leakage_group'],
                        'camera':obj['camera'],'split':obj['split'],'prompt_mode':prompt_mode,'points':points,'labels':labels,
                        'mode':mode,'predict_ms':elapsed,'metrics_analysis_grid':proxy_metrics,'metrics_native_grid':native,
                        'candidate_ranking_diagnostic':ranking if mode=='sam21_tiny' else None,
                        'prediction_path':str((assets/filename).resolve()),'prediction_sha256':sha256(assets/filename),
                        'process_rss_bytes':psutil.Process().memory_info().rss})
                print(obj['name'],prompt_mode,'SAM native IoU',round(records[-1]['metrics_native_grid']['iou'] or 0,4),flush=True)
    except Exception as exc:
        completion='failed';error=type(exc).__name__+': '+str(exc)
    memory=psutil.Process().memory_info()
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'completion':completion,'error':error,'plan_sha256':sha256(plan_path),'probe_sha256':sha256(__file__),
        'reviewed_export_sha256':sha256(export),'model_sha256':sha256(checkpoint),'model':model.metadata,
        'model_load_ms':load_ms,'image_encodings':encodings,'records':records,
        'wall_seconds':time.perf_counter()-started,'process_peak_wset_bytes':getattr(memory,'peak_wset',None),
        'dependency_sha256':{str(Path(__file__).with_name(n)):sha256(Path(__file__).with_name(n)) for n in ['click_segmentation.py','study_click_refinement.py']},
        'python':platform.python_version(),'numpy':np.__version__,'pillow':pillow_version,'psutil':psutil.__version__,'threads':threads,'device':'cpu','precision':'float32',
        'training_started':False,'reserved_data_opened':False,'limits':plan['limits'],
        'selection':'Highest internal model confidence; oracle candidate IoU is diagnostic only, never selection',
        'boundary_metric_domain':'Analysis grid only, tolerance 2 analysis pixels; native IoU uses unresized reviewed truth'}
    write_json(output,result)
    if error:raise RuntimeError(error)
    return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('plan',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();result=run(a.plan,a.output)
    print(json.dumps({'completion':result['completion'],'records':len(result['records']),'wall_seconds':result['wall_seconds']}))
