"""Read fixed SAM snapshots after all training; never choose or update weights."""
import argparse
import datetime
import hashlib
import html
import json
from pathlib import Path
import time

import numpy as np
from PIL import Image
import psutil
import torch
import torch.nn.functional as F
from click_segmentation import sha256,write_json
from evaluate_transfer_segmentation import evaluation_example,scores,summarize
from sam_photo_fit import decode_candidates
from sam_transfer_data import FeatureCache


def run(plan_path,output):
    from sam2.build_sam import build_sam2
    plan=json.loads(plan_path.read_text(encoding='utf-8'));started=time.perf_counter()
    if output.exists():raise FileExistsError(output)
    if sha256(plan['manifest'])!=plan['manifest_sha256']:raise ValueError('Validation changed')
    for path,digest in plan['code_sha256'].items():
        if sha256(path)!=digest:raise ValueError('Source changed')
    if sha256(plan['base_checkpoint'])!=plan['base_checkpoint_sha256']:raise ValueError('Base changed')
    rows=json.loads(Path(plan['manifest']).read_text(encoding='utf-8'))['objects']
    if len(rows)!=25 or any(r['split']!='validation' for r in rows):raise ValueError('Validation only')
    states=[{'mode':'sam_official','path':None}]
    for trial in plan['trials']:
        result=json.loads(Path(trial['result']).read_text(encoding='utf-8'))
        if result['completion']!='complete':raise ValueError('Completed training required before validation')
        for ck in result['checkpoints']:
            if ck['step'] not in plan['evaluation_steps']:continue
            if sha256(ck['path'])!=ck['sha256']:raise ValueError('Snapshot changed')
            states.append({'mode':'sam_'+str(trial['seed'])+'_step'+str(ck['step']),'path':ck['path'],'sha256':ck['sha256']})
    assets=Path(plan['assets']);assets.mkdir(parents=True,exist_ok=False)
    torch.set_num_threads(2);torch.backends.cuda.matmul.allow_tf32=False;torch.backends.cudnn.allow_tf32=False
    model=build_sam2('configs/sam2.1/sam2.1_hiera_t.yaml',plan['base_checkpoint'],device='cuda',apply_postprocessing=False).eval()
    cache=FeatureCache(model,assets/'encoder-cache',512*1024**2)
    records=[];cards=[]
    try:
        for state in states:
            if state['path']:
                ck=torch.load(state['path'],map_location='cpu',weights_only=True)
                if ck['base_checkpoint_sha256']!=plan['base_checkpoint_sha256']:raise ValueError('Snapshot base differs')
                for name,values in ck['heads'].items():getattr(model,name).load_state_dict(values)
                del ck
            model.eval()
            for row in rows:
                if time.time()>plan['deadline_unix'] or time.perf_counter()-started>plan['max_seconds']:
                    raise TimeoutError('Evaluation budget reached')
                if psutil.virtual_memory().percent>=92:raise MemoryError('Memory budget reached')
                rgb,target,points,proxy_labels=evaluation_example(row,512)
                key=hashlib.sha256((row['source_sha256']+'|'+plan['base_checkpoint_sha256']+'|letterbox512-fp32-v1').encode()).hexdigest()
                features=cache.get(key,rgb)
                coords=torch.tensor(points,dtype=torch.float32,device='cuda')[None]*1024
                labels=torch.tensor(row['labels'],dtype=torch.int32,device='cuda')[None]
                tick=time.perf_counter()
                with torch.inference_mode():
                    logits,quality=decode_candidates(model,features,(coords,labels))
                    if not torch.isfinite(logits).all() or not torch.isfinite(quality).all():raise ValueError('Nonfinite predictions')
                    chosen=1+int(quality[0,1:].argmax())
                    pred=F.interpolate(logits[:,chosen:chosen+1].clamp(-32,32),size=(512,512),mode='bilinear',align_corners=False)[0,0].cpu().numpy()>0
                path=assets/(row['object_id']+'-'+state['mode']+'.png');Image.fromarray(pred.astype(np.uint8)*255).save(path)
                records.append({'object_id':row['object_id'],'case_id':row['case_id'],'category':row['category'],
                    'leakage_group':row['leakage_group'],'mode':state['mode'],'truth_sha256':row['truth_sha256'],
                    'metrics':scores(pred,target==255,target!=128,points,row['labels']),
                    'proxy_prompt_labels':proxy_labels,'predicted_scores':quality[0].tolist(),'selected_index':chosen,
                    'selection':'Highest internal score among three multimasks, same official evaluation policy.',
                    'prediction_seconds':time.perf_counter()-tick,'prediction':str(path.resolve()),'prediction_sha256':sha256(path)})
                overlay=rgb.copy();overlay[pred]=(overlay[pred]*.5+np.array([0,210,235])*.5).astype(np.uint8)
                overlay[target==128]=(overlay[target==128]*.5+np.array([245,164,54])*.5).astype(np.uint8)
                Image.fromarray(overlay).save(assets/(row['object_id']+'-'+state['mode']+'.jpg'),quality=92)
            print('evaluated',state['mode'],flush=True)
        for row in rows:
            figures=[]
            for state in states:
                figures.append('<figure><figcaption>'+state['mode']+'</figcaption><img loading="lazy" src="'+row['object_id']+'-'+state['mode']+'.jpg"></figure>')
            cards.append('<article><h2>'+html.escape(Path(row['image']).name+' / '+row['name'])+'</h2><div>'+''.join(figures)+'</div></article>')
        (assets/'index.html').write_text('<!doctype html><meta charset="utf-8"><title>SAM adaptation</title><style>body{background:#222830;color:white;font:16px system-ui;margin:24px}article div{display:flex;flex-wrap:wrap;gap:12px}figure{width:24%;margin:0}img{width:100%}</style><h1>SAM : etats fixes, validation humaine</h1><p>Cyan : prediction ; orange : exclu des mesures. Grille 512, pas une qualification native.</p>'+''.join(cards),encoding='utf-8')
        result={'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),'plan_sha256':sha256(plan_path),
            'states':states,'records':records,'summary':summarize(records),'training_started':False,'test_pixels_opened':False,
            'wall_seconds':time.perf_counter()-started,'peak_wset_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),
            'limits':['Validation read only after both training runs; fixed snapshots, no automatic model selection.',
                      '512 letterbox, unknown pixels excluded; not native contour qualification.',
                      'Small imbalanced training and small AI-assisted human-reviewed validation.']}
        write_json(output,result);return result
    finally:
        cache.clear()


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('plan',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();run(a.plan,a.output)
