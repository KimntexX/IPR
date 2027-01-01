"""Can the unchanged current model fit two distinct masks of one TRAIN photo?"""
import argparse
import datetime
import json
import os
from pathlib import Path
import time
os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG',':4096:8')
import torch
import psutil
import numpy as np
from filelock import FileLock
from click_segmentation import sha256,write_json
from conv_segmentation_data import load_compact_example,materialize_example
from conv_fit_checkpoints import save_slot,latest_slot
from prompted_conv_segmenter import MODEL_ID,PromptedConvSegmenter,segmentation_loss


def select_train_pair(rows,object_ids):
    if len(object_ids)!=2 or len(set(object_ids))!=2:raise ValueError('Two distinct masks required')
    indexed={row['object_id']:row for row in rows}
    selected=[indexed[key] for key in object_ids]
    if any(row['split']!='train' for row in selected):raise ValueError('Train-only probe, validation is forbidden')
    for key in ('capture_id','case_id','source_sha256'):
        if len({row[key] for row in selected})!=1:raise ValueError('Both targets must share one identical photo')
    return selected


def assess(model,rgb,target,guides,rows):
    capture={}
    def hook(_module,inputs,output):
        capture['input_max']=float(inputs[0].detach().abs().max())
        capture['raw']=output.detach()
    handle=model.condition.register_forward_hook(hook)
    try:
        model.eval()
        with torch.inference_mode():logits=model(rgb,guides)
    finally:handle.remove()
    if not torch.isfinite(logits).all() or not torch.isfinite(capture['raw']).all():
        raise ValueError('Nonfinite prediction or conditioning')
    predictions=logits>=0;records=[]
    for i,row in enumerate(rows):
        valid=target[i]!=128;truth=target[i]==255
        intersection=int((predictions[i]&truth&valid).sum());union=int(((predictions[i]|truth)&valid).sum())
        positive=guides[i,:1]==1;negative=guides[i,1:]==1
        records.append({'object_id':row['object_id'],'iou':intersection/union,
            'positive_count':int(positive.sum()),'positive_hit':int((predictions[i]&positive).sum()),
            'negative_count':int(negative.sum()),'negative_hit':int((~predictions[i]&negative).sum())})
    raw=capture['raw']
    metrics={'objects':records,'mean_iou':sum(r['iou'] for r in records)/2,'min_iou':min(r['iou'] for r in records),
        'all_given_clicks_respected':all(r['positive_hit']==r['positive_count'] and r['negative_hit']==r['negative_count'] for r in records),
        'condition_input_max_abs':capture['input_max'],'condition_max_abs':float(raw.abs().max()),
        'condition_fraction_abs_ge3':float((raw.abs()>=3).float().mean()),
        'condition_raw_difference_between_targets':float((raw[0]-raw[1]).abs().max()),
        'condition_effective_difference_between_targets':float((.25*raw[0].tanh()-.25*raw[1].tanh()).abs().max())}
    return metrics,predictions.detach().cpu()


def run(plan_path,output,resume=False):
    plan_path,output=Path(plan_path),Path(output)
    if output.exists():raise FileExistsError('Choose a new canonical output path')
    plan=json.loads(plan_path.read_text(encoding='utf-8'));plan_hash=sha256(plan_path)
    names=['study_conv_train_fit.py','conv_fit_checkpoints.py','prompted_conv_segmenter.py','conv_segmentation_data.py']
    codes={n:sha256(Path(__file__).with_name(n)) for n in names}
    if plan['model_id']!=MODEL_ID or plan['code_sha256']!=codes:raise ValueError('Frozen source/model differs')
    if plan['model_config_sha256']!=sha256(Path(__file__).with_name('segmentation_model.json')):
        raise ValueError('Frozen model configuration differs')
    manifest=Path(plan['manifest'])
    if sha256(manifest)!=plan['manifest_sha256']:raise ValueError('Manifest changed')
    rows=select_train_pair(json.loads(manifest.read_text(encoding='utf-8'))['objects'],plan['object_ids'])
    if plan['steps']!=1024 or plan['side']!=512:raise ValueError('Unexpected diagnostic budget')
    assets=Path(plan['assets']).resolve();build=(Path.cwd()/'build-patch_detection').resolve()
    if not assets.is_relative_to(build) or assets==build:raise ValueError('Assets must stay inside this worktree build')
    if resume:
        if not assets.is_dir():raise ValueError('Missing resume directory')
        if (assets/'last.pt').exists():raise ValueError('Completed fit already has an immutable final checkpoint')
    else:assets.mkdir(exist_ok=False)
    with FileLock(str(assets/'run.lock'),timeout=0):
        return fit_locked(plan_path,plan,plan_hash,codes,rows,assets,output,resume)


def fit_locked(plan_path,plan,plan_hash,codes,rows,assets,output,resume):
    started=time.perf_counter();elapsed_base=0.;losses=[];evaluations={};resume_errors=[];segments=1
    torch.set_num_threads(2);torch.manual_seed(plan['seed']);torch.use_deterministic_algorithms(True)
    if not torch.cuda.is_available():raise ValueError('CUDA required')
    torch.backends.cuda.matmul.allow_tf32=False;torch.backends.cudnn.allow_tf32=False;torch.backends.cudnn.benchmark=False
    model=optimizer=None;completed=0;status='complete';error=None;predictions=None;last_path=None
    def budget():
        if Path(plan['cancel_flag']).exists():raise InterruptedError('Cancelled by flag')
        if elapsed_base+time.perf_counter()-started>plan['max_seconds']:raise TimeoutError('Fit budget reached')
        if psutil.virtual_memory().percent>=92 or psutil.Process().memory_info().rss>3*1024**3:
            raise MemoryError('Host memory budget reached')
        if torch.cuda.memory_allocated()>4*1024**3:raise MemoryError('GPU allocation budget reached')
    def snapshot():
        return {'model_id':MODEL_ID,'plan_sha256':plan_hash,'code_sha256':codes,'completed_steps':completed,
                'model':model.state_dict(),'optimizer':optimizer.state_dict(),'losses':losses,'evaluations':evaluations,
                'elapsed_seconds':elapsed_base+time.perf_counter()-started,'segments':segments,
                'torch_rng':torch.get_rng_state(),'cuda_rng':torch.cuda.get_rng_state()}
    try:
        budget();cache={};examples=[materialize_example(load_compact_example(r,512,cache)) for r in rows]
        if not torch.equal(examples[0][0],examples[1][0]):raise ValueError('RGB inputs differ')
        rgb,target,guides=(torch.cat([e[i] for e in examples]).cuda() for i in range(3))
        shared=int(((target[0]==255)&(target[1]==255)).sum());union=int(((target[0]==255)|(target[1]==255)).sum())
        if shared/union>.01:raise ValueError('Selected foreground masks are not sufficiently disjoint')
        model=PromptedConvSegmenter().cuda();optimizer=torch.optim.Adam(model.parameters(),lr=plan['learning_rate'])
        if resume:
            _,state,resume_errors=latest_slot(assets,plan_hash,codes,MODEL_ID)
            model.load_state_dict(state['model']);optimizer.load_state_dict(state['optimizer'])
            completed=state['completed_steps'];losses=state['losses'];evaluations=state['evaluations']
            elapsed_base=state['elapsed_seconds'];segments=state['segments']+1
            torch.set_rng_state(state['torch_rng']);torch.cuda.set_rng_state(state['cuda_rng'])
        else:
            evaluations['0'],_=assess(model,rgb,target,guides,rows)
            save_slot(assets,'resume-a.pt',snapshot())
        for step in range(completed,plan['steps']):
            budget();model.train();optimizer.zero_grad(set_to_none=True)
            loss=segmentation_loss(model(rgb,guides),target,guides)
            if not torch.isfinite(loss):raise ValueError('Nonfinite loss')
            loss.backward();parameters=list(model.named_parameters())
            if any(p.grad is None for _,p in parameters):raise ValueError('Missing gradient')
            if not torch.stack([torch.isfinite(p.grad).all() for _,p in parameters]).all():
                raise ValueError('Nonfinite gradient')
            record={'step':step+1,'loss':float(loss.detach())}
            if (step+1)%64==0:
                norms={}
                for group in ('encoder','context','condition','bottleneck','decoder','head'):
                    terms=[p.grad.detach().double().square().sum() for name,p in parameters if name.startswith(group+'.')]
                    norms[group]=float(torch.stack(terms).sum().sqrt())
                record['gradient_l2']=norms
            optimizer.step();completed=step+1;losses.append(record)
            if completed%128==0:
                evaluations[str(completed)],predictions=assess(model,rgb,target,guides,rows)
                slot='resume-b.pt' if (completed//128)%2 else 'resume-a.pt'
                save_slot(assets,slot,snapshot())
                (assets/'progress.json').write_text(json.dumps({'completed_steps':completed,'seed':plan['seed'],
                    'mean_train_iou':evaluations[str(completed)]['mean_iou'],'loss':record['loss']}),encoding='utf-8')
                print('step',completed,'loss',round(record['loss'],5),'train IoU',round(evaluations[str(completed)]['mean_iou'],4),flush=True)
        if any(sha256(Path(__file__).with_name(n))!=h for n,h in codes.items()):raise ValueError('Source changed during fit')
        last_path=save_slot(assets,'last.pt',snapshot(),replace=False)
        if predictions is None:_,predictions=assess(model,rgb,target,guides,rows)
        for i,row in enumerate(rows):
            with (assets/(row['object_id']+'.npy')).open('xb') as stream:np.save(stream,predictions[i,0].numpy(),allow_pickle=False)
    except Exception as exc:
        status='incomplete';error=type(exc).__name__+': '+str(exc)
        # Keep the last completed evaluation checkpoint intact. An exception may
        # interrupt an optimizer update; such an intermediate state is not resumable.
    last=evaluations.get(str(plan['steps']))
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'completion':status,'error':error,'model_id':MODEL_ID,'plan_sha256':plan_hash,'code_sha256':codes,
        'completed_steps':completed,'losses':losses,'train_evaluations':evaluations,
        'fit_passed':status=='complete' and last is not None and last['min_iou']>=plan['criteria']['min_iou'] and last['all_given_clicks_respected'],
        'resumed':resume,'resume_slot_errors':resume_errors,'segments':segments,
        'wall_seconds_active':elapsed_base+time.perf_counter()-started,
        'checkpoint':str(last_path) if last_path else None,'checkpoint_sha256':sha256(last_path) if last_path else None,
        'peak_host_wset_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),
        'peak_cuda_allocated_bytes':torch.cuda.max_memory_allocated(),'torch':torch.__version__,
        'object_ids':[r['object_id'] for r in rows],'validation_pixels_opened':False,'final_test_opened':False,
        'limits':['Training fit only on two masks of one photo, no generalization/quality qualification',
                  'Same RGB with different target guides; not an unconditioned single-mask memorization test',
                  'Fixed final state, no learning-rate/threshold selection on validation',
                  'Alternating flushed checkpoints reduce power-failure loss; corrupt slots are not accepted']}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('plan',type=Path);p.add_argument('output',type=Path)
    p.add_argument('--resume',action='store_true');a=p.parse_args();r=run(a.plan,a.output,a.resume)
    print({k:r[k] for k in ('completion','completed_steps','fit_passed','error')})
    raise SystemExit(0 if r['completion']=='complete' else 1)
