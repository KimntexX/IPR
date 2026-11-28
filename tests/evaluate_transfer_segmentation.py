"""Frozen validation evaluation: no fitting, prompt relocation or model selection."""
import argparse
import datetime
import html
import json
import os
from pathlib import Path
import time

import numpy as np
from PIL import Image
import psutil
import torch

from click_segmentation import read_rgb,sha256,write_json,validate_reference,metrics,range_mask,Sam21
from prompted_conv_segmenter import MODEL_ID,PromptedConvSegmenter,prompt_maps


def evaluation_example(row,side):
    """Validate native guides; report proxy collisions rather than moving them."""
    if row['split']!='validation':raise ValueError('Validation only')
    if sha256(row['image'])!=row['source_sha256'] or sha256(row['truth'])!=row['truth_sha256']:
        raise ValueError('Frozen reference changed')
    with Image.open(row['truth']) as im:truth=np.array(im)
    validate_reference(truth,row['points'],row['labels'])
    rgb,metadata=read_rgb(row['image'],side)
    if tuple(metadata['oriented_source_size'])!=(truth.shape[1],truth.shape[0]):
        raise ValueError('Native source and mask sizes differ')
    h,w=rgb.shape[:2];left,top=(side-w)//2,(side-h)//2
    image=np.zeros((side,side,3),np.uint8);image[top:top+h,left:left+w]=rgb
    target=np.full((side,side),128,np.uint8)
    target[top:top+h,left:left+w]=np.asarray(Image.fromarray(truth).resize((w,h),Image.Resampling.NEAREST))
    points=np.array([[(x*w+left)/side,(y*h+top)/side] for x,y in row['points']])
    xy=(points*side).astype(int)
    proxy_labels=target[xy[:,1],xy[:,0]].tolist()
    return image,target,points,proxy_labels


def scores(pred,truth,valid,points,labels):
    result=metrics(pred,truth,valid)
    tp=int(np.count_nonzero(pred&truth&valid));fp=int(np.count_nonzero(pred&~truth&valid))
    fn=int(np.count_nonzero(~pred&truth&valid))
    xy=(points*np.array([pred.shape[1],pred.shape[0]])).astype(int)
    result.update(true_positive=tp,false_positive=fp,false_negative=fn,
                  precision=tp/(tp+fp) if tp+fp else 0.,recall=tp/(tp+fn) if tp+fn else 0.,
                  clicks_respected=bool(np.array_equal(pred[xy[:,1],xy[:,0]],np.array(labels,dtype=bool))))
    return result


def summarize(records):
    result={}
    for mode in sorted({r['mode'] for r in records}):
        rows=[r for r in records if r['mode']==mode]
        photo_means=[np.mean([r['metrics']['iou'] for r in rows if r['case_id']==cid])
                     for cid in sorted({r['case_id'] for r in rows})]
        result[mode]={'objects':len(rows),'iou_object_median':float(np.median([r['metrics']['iou'] for r in rows])),
            'iou_photo_macro_mean':float(np.mean(photo_means)),
            'boundary_f_object_median':float(np.median([r['metrics']['boundary_f'] for r in rows if r['metrics']['boundary_f'] is not None])),
            'clicks_respected_objects':sum(r['metrics']['clicks_respected'] for r in rows),
            'category_iou_macro':{c:float(np.mean([r['metrics']['iou'] for r in rows if r['category']==c])) for c in sorted({r['category'] for r in rows})}}
    return result


def run(plan_path,output,assets):
    started=time.perf_counter();plan=json.loads(plan_path.read_text(encoding='utf-8'))
    if output.exists():raise FileExistsError(output)
    assets.mkdir(parents=True,exist_ok=False)
    manifest=Path(plan['manifest'])
    if sha256(manifest)!=plan['manifest_sha256']:raise ValueError('Manifest changed')
    rows=json.loads(manifest.read_text(encoding='utf-8'))['objects']
    if len(rows)!=25 or any(r['split']!='validation' for r in rows):raise ValueError('Frozen 25-object validation required')
    for path,digest in plan['code_sha256'].items():
        if sha256(path)!=digest:raise ValueError('Evaluation source changed')
    device=plan['device'];torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32=False;torch.backends.cudnn.allow_tf32=False
    torch.backends.cudnn.benchmark=False
    checkpoint=Path(plan['sam_checkpoint'])
    if sha256(checkpoint)!=plan['sam_checkpoint_sha256']:raise ValueError('SAM changed')
    sam=Sam21(checkpoint,2);sam.predictor.model.to(device)
    models=[]
    for entry in plan['cnn']:
        if sha256(entry['checkpoint'])!=entry['sha256']:raise ValueError('CNN changed')
        state=torch.load(entry['checkpoint'],map_location='cpu',weights_only=True)
        if state['model_id']!=MODEL_ID or state['completed_steps']!=40960:raise ValueError('Wrong CNN state')
        model=PromptedConvSegmenter().eval().to(device);model.load_state_dict(state['model'])
        models.append((entry['mode'],model));del state
    records=[];encodings=[];cards=[];encoded=None
    for row in sorted(rows,key=lambda r:(r['case_id'],r['object_id'])):
        if time.perf_counter()-started>plan['budget_seconds'] or psutil.virtual_memory().percent>=92:
            raise RuntimeError('Evaluation resource budget reached')
        rgb,target,points,proxy_labels=evaluation_example(row,512)
        truth=target==255;valid=target!=128
        if encoded!=row['case_id']:
            tick=time.perf_counter();sam.prepare(rgb)
            encodings.append({'case_id':row['case_id'],'seconds':time.perf_counter()-tick})
            encoded=row['case_id']
        predictions={}
        image=torch.from_numpy(rgb.copy()).permute(2,0,1).unsqueeze(0).to(device).float()/255
        guides=prompt_maps(points.tolist(),row['labels'],512,512).to(device)
        for mode in ['luminance','color','combined','sam21_tiny']+[m for m,_ in models]:
            tick=time.perf_counter();ranking=None
            if mode=='sam21_tiny':pred,ranking=sam.predict(rgb,points,row['labels'])
            elif mode in ['luminance','color','combined']:pred=range_mask(rgb,points,row['labels'],mode)
            else:
                model=dict(models)[mode]
                with torch.inference_mode():logits=model(image,guides)
                if not torch.isfinite(logits).all():raise ValueError('Nonfinite CNN output')
                pred=logits[0,0].cpu().numpy()>=0
            if device=='cuda':torch.cuda.synchronize()
            elapsed=time.perf_counter()-tick;predictions[mode]=pred
            path=assets/(row['object_id']+'-'+mode+'.png');Image.fromarray(pred.astype(np.uint8)*255).save(path)
            records.append({'case_id':row['case_id'],'object_id':row['object_id'],'name':row['name'],
                'category':row['category'],'camera':row['camera'],'leakage_group':row['leakage_group'],
                'source_sha256':row['source_sha256'],'truth_sha256':row['truth_sha256'],'points':row['points'],
                'labels':row['labels'],'proxy_prompt_labels':proxy_labels,'mode':mode,'metrics':scores(pred,truth,valid,points,row['labels']),
                'prediction_seconds':elapsed,'ranking':ranking,'prediction':str(path.resolve()),'prediction_sha256':sha256(path)})
        figures=[]
        for mode,mask in [('source',None),('reference',truth)]+list(predictions.items()):
            overlay=rgb.copy()
            if mask is not None:overlay[mask]=(overlay[mask]*.5+np.array([0,210,235])*.5).astype(np.uint8)
            overlay[~valid]=(overlay[~valid]*.5+np.array([245,164,54])*.5).astype(np.uint8)
            path=assets/(row['object_id']+'-'+mode+'-overlay.jpg');Image.fromarray(overlay).save(path,quality=92)
            figures.append('<figure><figcaption>'+mode+'</figcaption><img loading="lazy" src="'+path.name+'"></figure>')
        cards.append('<article><h2>'+html.escape(Path(row['image']).name+' / '+row['name'])+'</h2><div>'+''.join(figures)+'</div></article>')
        write_json(assets/('progress-'+str(len(cards)).zfill(3)+'.json'),
                   {'completed_objects':len(cards),'total':len(rows)})
        print('evaluated',len(cards),'/',len(rows),flush=True)
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'plan_sha256':sha256(plan_path),'records':records,'summary':summarize(records),'sam_metadata':sam.metadata,
        'encodings':encodings,'wall_seconds':time.perf_counter()-started,'device':device,'torch':str(torch.__version__),
        'peak_wset_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),
        'peak_cuda_bytes':torch.cuda.max_memory_allocated() if device=='cuda' else None,
        'training_started':False,'reserved_test_opened':False,
        'limits':['512 letterbox comparison, not native-resolution contour qualification.',
                  'Unknown pixels and neighbouring boundaries excluded; report valid support.',
                  'Existing recorded prompts only, no relocation or oracle mask selection.',
                  'Two fixed CNN seeds, no best-seed selection. SAM internal score chooses mask.',
                  'AI-assisted human-reviewed validation; small groups, no blind final test.']}
    (assets/'index.html').write_text('<!doctype html><meta charset="utf-8"><title>B5 evaluation</title><style>body{background:#222830;color:#eee;font:16px system-ui;margin:24px}article div{display:flex;flex-wrap:wrap;gap:12px}figure{width:24%;margin:0}img{width:100%}article{margin:30px 0}</style><h1>Evaluation des modeles sur 25 objets relus</h1><p>Cyan : sortie du modele ou reference indiquee ; orange : pixels exclus. Grille 512, aucun apprentissage.</p>'+''.join(cards),encoding='utf-8')
    write_json(output,result)
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ['plan','output','assets']:parser.add_argument(name,type=Path)
    args=parser.parse_args();run(args.plan,args.output,args.assets)
