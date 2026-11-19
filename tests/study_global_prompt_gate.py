"""Frozen synthetic engineering gate for global click selection, no user photos."""
import argparse
import datetime
import json
from itertools import islice
import os
from pathlib import Path
import time

os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG', ':4096:8')
import numpy as np
import psutil
import torch
from click_segmentation import sha256, write_json
from prompted_conv_segmenter import MODEL_ID, PromptedConvSegmenter, segmentation_loss
from synthetic_prompt_shapes import held_out, training_batch


def evaluate(model, held_out_seed, device, assets, prefix):
    model.eval();records=[]
    examples=iter(held_out(held_out_seed))
    with torch.inference_mode():
        while chunk:=list(islice(examples,4)):
            rgb,target,guides,far=(torch.cat([e[1][i] for e in chunk]).to(device) for i in range(4))
            logits=model(rgb,guides)
            if not torch.isfinite(logits).all():raise ValueError('Nonfinite output')
            pred=logits>=0
            for i,(name,_) in enumerate(chunk):
                selected=target[i]==255
                intersection=int((pred[i]&selected).sum());union=int((pred[i]|selected).sum())
                positive=guides[i,:1]==1;negative=guides[i,1:]==1
                records.append({'case':name,'iou':intersection/union,
                    'far_recall':int((pred[i]&far[i]).sum())/int(far[i].sum()),
                    'positive_total':int(positive.sum()),'positive_hit':int((pred[i]&positive).sum()),
                    'negative_total':int(negative.sum()),'negative_hit':int((~pred[i]&negative).sum())})
                if prefix=='last':
                    path=assets/(name+'.npy')
                    with path.open('xb') as stream:np.save(stream,pred[i,0].cpu().numpy(),allow_pickle=False)
    total_pos=sum(r['positive_total'] for r in records);total_neg=sum(r['negative_total'] for r in records)
    return {'records':records,'mean_iou':sum(r['iou'] for r in records)/len(records),
            'min_iou':min(r['iou'] for r in records),'mean_far_recall':sum(r['far_recall'] for r in records)/len(records),
            'positive_fraction':sum(r['positive_hit'] for r in records)/total_pos,
            'negative_fraction':sum(r['negative_hit'] for r in records)/total_neg if total_neg else 1.}


def run(plan_path, output):
    plan_path,output=Path(plan_path),Path(output)
    if output.exists():raise FileExistsError(output)
    plan=json.loads(plan_path.read_text(encoding='utf-8'))
    if plan['model_id']!=MODEL_ID or plan['steps']!=1024 or plan['seeds']!=[1729,2718]:
        raise ValueError('Unexpected fixed gate configuration')
    codes={name:sha256(Path(__file__).with_name(name)) for name in
           ['study_global_prompt_gate.py','prompted_conv_segmenter.py','synthetic_prompt_shapes.py']}
    if codes!=plan['source_sha256']:
        raise ValueError('Source differs from the frozen synthetic plan')
    if plan['model_config_sha256']!=sha256(Path(__file__).with_name('segmentation_model.json')):
        raise ValueError('Model configuration differs from the frozen synthetic plan')
    if not torch.cuda.is_available():raise ValueError('CUDA required for this frozen gate')
    assets=Path(plan['assets']);assets.mkdir(exist_ok=False)
    torch.set_num_threads(2);torch.use_deterministic_algorithms(True)
    torch.backends.cuda.matmul.allow_tf32=False;torch.backends.cudnn.allow_tf32=False
    torch.backends.cudnn.benchmark=False
    started=time.perf_counter();results=[];status='complete';error=None
    def budget():
        if Path(plan['cancel_flag']).exists():raise InterruptedError('Cancelled by flag')
        if time.perf_counter()-started>plan['max_seconds']:raise TimeoutError('Gate wall budget reached')
        host=psutil.virtual_memory();rss=psutil.Process().memory_info().rss
        if host.percent>=92 or rss>3*1024**3:
            raise MemoryError(f'Host budget: system {host.percent}% / process {rss/1024**3:.3f} GiB')
        if torch.cuda.memory_allocated()>4*1024**3:raise MemoryError('GPU allocation budget reached')
    try:
        for seed in plan['seeds']:
            budget();torch.manual_seed(seed);torch.cuda.reset_peak_memory_stats()
            model=PromptedConvSegmenter().cuda();optimizer=torch.optim.Adam(model.parameters(),lr=plan['learning_rate'])
            seed_assets=assets/str(seed);seed_assets.mkdir()
            initial=evaluate(model,plan['held_out_seed'],'cuda',seed_assets,'initial')
            rng=np.random.default_rng(100000+seed);losses=[];seen=0
            for step in range(plan['steps']):
                budget();model.train()
                rgb,target,guides,_=(t.cuda() for t in training_batch(rng,4))
                optimizer.zero_grad(set_to_none=True)
                loss=segmentation_loss(model(rgb,guides),target,guides)
                if not torch.isfinite(loss):raise ValueError('Nonfinite loss')
                loss.backward()
                if any(p.grad is None or not torch.isfinite(p.grad).all() for p in model.parameters()):
                    raise ValueError('Invalid gradient')
                optimizer.step();seen+=4
                losses.append(float(loss.detach()))
                if (step+1)%64==0:
                    print('seed',seed,'step',step+1,'loss',round(losses[-1],5),flush=True)
                    (assets/'progress.json').write_text(json.dumps({'seed':seed,'completed_steps':step+1,
                        'wall_seconds':time.perf_counter()-started,'loss':losses[-1]}),encoding='utf-8')
            last=evaluate(model,plan['held_out_seed'],'cuda',seed_assets,'last')
            threshold=plan['criteria'];passed=all(last[key]>=value for key,value in threshold.items())
            checkpoint=seed_assets/'last.pt'
            with checkpoint.open('xb') as stream:torch.save({'model_id':MODEL_ID,'model':model.state_dict(),
                'optimizer':optimizer.state_dict(),'completed_steps':plan['steps'],'seed':seed,
                'torch_rng':torch.get_rng_state(),'cuda_rng':torch.cuda.get_rng_state(),
                'numpy_rng':rng.bit_generator.state,'plan_sha256':sha256(plan_path)},stream)
            results.append({'seed':seed,'initial':initial,'last':last,'gate_passed':passed,'losses':losses,
                'training_examples':seen,'checkpoint':str(checkpoint),'checkpoint_sha256':sha256(checkpoint),
                'peak_cuda_allocated_bytes':torch.cuda.max_memory_allocated(),
                'peak_cuda_reserved_bytes':torch.cuda.max_memory_reserved()})
            del model,optimizer,loss,rgb,target,guides
        if any(sha256(Path(__file__).with_name(n))!=h for n,h in codes.items()):
            raise ValueError('Code changed during gate')
    except Exception as exc:status='incomplete';error=type(exc).__name__+': '+str(exc)
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'completion':status,'error':error,'plan_sha256':sha256(plan_path),'model_id':MODEL_ID,
        'parameters':2178273,'torch':torch.__version__,'numpy':np.__version__,
        'device':torch.cuda.get_device_name(),'precision':'FP32 TF32 off','code_sha256':codes,
        'results':results,'gate_passed':status=='complete' and len(results)==2 and all(r['gate_passed'] for r in results),
        'wall_seconds':time.perf_counter()-started,'peak_host_wset_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),
        'natural_images_opened':False,'final_photographic_test_opened':False,
        'limits':['Engineering gate only, no photographic quality or object recognition claim',
                  'Heldout includes 32 paired scenes and 16 single scenes, 80 prompted examples, not 80 independent images',
                  'Last state only; no threshold/hyperparameter selection after evaluation',
                  'V002 changes context, conditioning, coordinates and click loss together; no attribution to one alone']}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('plan',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();result=run(a.plan,a.output)
    print({k:result[k] for k in ['completion','error','gate_passed','wall_seconds']})
    raise SystemExit(0 if result['completion']=='complete' else 1)
