"""Fixed validation witnesses on the identical 512 RGB/guide grid; never train."""
import argparse
import datetime
import json
from pathlib import Path
import time
import numpy as np
import psutil
from click_segmentation import Sam21, range_mask, metrics, sha256, write_json
from conv_segmentation_data import load_example


def run(plan_path, output):
    started=time.perf_counter()
    plan_path,output=Path(plan_path),Path(output)
    if output.exists():raise FileExistsError(output)
    plan=json.loads(plan_path.read_text(encoding='utf-8'))
    manifest=Path(plan['manifest']);checkpoint=Path(plan['checkpoint'])
    if sha256(manifest)!=plan['manifest_sha256'] or sha256(checkpoint)!=plan['checkpoint_sha256']:
        raise ValueError('Frozen inputs changed')
    rows=json.loads(manifest.read_text(encoding='utf-8'))['objects']
    validation=[r for r in rows if r['split']=='validation']
    if not validation or any(r['split']=='test' for r in rows):raise ValueError('Development manifest required')
    assets=Path(plan['asset_directory']);assets.mkdir(exist_ok=False)
    model=Sam21(checkpoint,1)
    records=[];cache={};encoded=None;image_encodings=[]
    for row in sorted(validation,key=lambda r:(r['source_sha256'],r['object_id'])):
        if time.perf_counter()-started>300 or psutil.virtual_memory().percent>=92:
            raise RuntimeError('Baseline resource budget reached')
        image,target,guides=load_example(row,512,cache)
        rgb=(image[0].permute(1,2,0).numpy()*255).round().astype(np.uint8)
        h,w=cache[row['source_sha256']][0].shape[:2]
        left,top=(512-w)//2,(512-h)//2
        points=np.asarray([[(x*w+left)/512,(y*h+top)/512] for x,y in row['points']])
        truth=target[0,0].numpy()==255;valid=target[0,0].numpy()!=128
        if encoded!=row['source_sha256']:
            tick=time.perf_counter();model.prepare(rgb);encoded=row['source_sha256']
            image_encodings.append({'source_sha256':encoded,'prepare_seconds':time.perf_counter()-tick})
        for mode in ['luminance','color','combined','sam21_tiny']:
            tick=time.perf_counter()
            if mode=='sam21_tiny':
                with model.torch.inference_mode():
                    masks,scores,_=model.predictor.predict(point_coords=points*512,
                        point_labels=np.asarray(row['labels']),multimask_output=True)
                selected=int(np.argmax(scores));pred=masks[selected].astype(bool)
                ranking={'scores':scores.tolist(),'selected_index':selected,'policy':'highest internal score, never truth'}
            else:
                pred=range_mask(rgb,points,row['labels'],mode);ranking=None
            elapsed=time.perf_counter()-tick
            path=assets/(row['object_id']+'-'+mode+'.npy')
            with path.open('xb') as stream:np.save(stream,pred,allow_pickle=False)
            records.append({'object_id':row['object_id'],'capture_id':row['capture_id'],
                'leakage_group':row['leakage_group'],'source_sha256':row['source_sha256'],
                'truth_sha256':row['truth_sha256'],'mode':mode,'metrics_512_letterbox':metrics(pred,truth,valid),
                'prediction_seconds':elapsed,'ranking':ranking,'prediction':str(path),'prediction_sha256':sha256(path)})
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'plan_sha256':sha256(plan_path),'manifest_sha256':sha256(manifest),'checkpoint_sha256':sha256(checkpoint),
        'model':model.metadata,'code_sha256':{n:sha256(Path(__file__).with_name(n)) for n in
            ['study_conv_segmentation_baselines.py','conv_segmentation_data.py','click_segmentation.py']},
        'records':records,'encodings':image_encodings,'wall_seconds':time.perf_counter()-started,
        'peak_process_wset_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),
        'training_started':False,'final_test_opened':False,
        'limits':['512 letterbox metrics, not native; unknown pixels excluded',
                  'Padding is black in inputs for every method, unknown in metrics',
                  'Frozen range thresholds .08/.12; no threshold or model tuning',
                  'Small exploratory validation set, not broad generalization evidence']}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('plan',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();r=run(a.plan,a.output);print('records',len(r['records']))
