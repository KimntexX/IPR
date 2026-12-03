"""Bounded head-only SAM adaptation. Validation is opened only by a later job."""
import argparse
from collections import Counter
import datetime
import hashlib
import json
import os
from pathlib import Path
import time

os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG',':4096:8')
import numpy as np
import psutil
import torch
from filelock import FileLock
from click_segmentation import sha256,write_json
from conv_segmentation_data import load_compact_example,photo_balanced_indices
from conv_fit_checkpoints import save_slot,latest_slot
from sam_adaptation import prepare_heads
from sam_photo_fit import decode_candidates,adaptation_loss
from sam_transfer_data import FeatureCache,prompt_interiors,training_prompt,check_disjoint

MODEL_ID='ipr-sam2-tiny-transfer-v001'


def parameter_digest(model,trainable):
    digest=hashlib.sha256()
    for name,value in model.named_parameters():
        if value.requires_grad==trainable:
            digest.update(name.encode());digest.update(value.detach().cpu().numpy().tobytes())
    return digest.hexdigest()


def run(plan_path,output,resume=False):
    plan=json.loads(plan_path.read_text(encoding='utf-8'))
    if output.exists():raise FileExistsError(output)
    if sha256(plan['checkpoint'])!=plan['checkpoint_sha256']:raise ValueError('Base weights changed')
    for path,digest in plan['code_sha256'].items():
        if sha256(path)!=digest:raise ValueError('Frozen source changed')
    for key in ('train_manifest','validation_manifest'):
        if sha256(plan[key])!=plan[key+'_sha256']:raise ValueError('Manifest changed')
    rows=json.loads(Path(plan['train_manifest']).read_text(encoding='utf-8'))['objects']
    validation=json.loads(Path(plan['validation_manifest']).read_text(encoding='utf-8'))['objects']
    check_disjoint(rows,validation) # Validation metadata only, no pixels or masks.
    assets=Path(plan['assets']).resolve();root=(Path.cwd()/'build-patch_detection').resolve()
    if not assets.is_relative_to(root) or assets==root:raise ValueError('Unsafe output directory')
    if not resume:assets.mkdir(parents=True,exist_ok=False)
    with FileLock(str(assets/'run.lock'),timeout=0):
        return fit(plan,sha256(plan_path),rows,assets,output,resume)


def fit(plan,plan_hash,rows,assets,output,resume):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor
    started=time.perf_counter();elapsed_base=0.;completed=0;losses=[];checkpoints=[]
    exposure=Counter();status='incomplete';error=None;final_path=None;cache=None
    initial_frozen=None;final_frozen=None;initial_heads=None;final_heads=None;parity=[]
    torch.set_num_threads(2);torch.manual_seed(plan['seed']);torch.use_deterministic_algorithms(True)
    torch.backends.cuda.matmul.allow_tf32=False;torch.backends.cudnn.allow_tf32=False
    torch.backends.cudnn.benchmark=False
    process=psutil.Process()
    def budget():
        if Path(plan['cancel_flag']).exists():raise InterruptedError('Cancelled by flag')
        if time.time()>=plan['deadline_unix'] or elapsed_base+time.perf_counter()-started>=plan['max_seconds']:
            raise TimeoutError('Training time budget reached')
        if psutil.virtual_memory().percent>=92 or process.memory_info().rss>plan['max_rss_bytes']:
            raise MemoryError('Host memory budget reached')
        if torch.cuda.memory_allocated()>plan['max_cuda_bytes']:raise MemoryError('CUDA budget reached')
    try:
        budget()
        if not torch.cuda.is_available():raise ValueError('CUDA unavailable')
        model=build_sam2('configs/sam2.1/sam2.1_hiera_t.yaml',plan['checkpoint'],device='cuda',apply_postprocessing=False)
        prepare=prepare_heads(model);initial_frozen=parameter_digest(model,False);initial_heads=parameter_digest(model,True)
        cache=FeatureCache(model,assets/'encoder-cache',plan['cache_bytes'])
        optimizer=torch.optim.AdamW([p for p in model.parameters() if p.requires_grad],lr=plan['learning_rate'],weight_decay=.01)
        examples=[];rgb_cache={}
        for row in rows:
            budget();example=load_compact_example(row,512,rgb_cache)
            small,positive,negative=prompt_interiors(example['mask'])
            examples.append({**example,'small':small.cuda(),'positive':positive,'negative':negative,'row':row})
        # Immutable photo buffers are shared across their examples, not copied.
        del rgb_cache
        def features(example):
            key=hashlib.sha256((example['row']['source_sha256']+'|'+plan['checkpoint_sha256']+'|letterbox512-fp32-v1').encode()).hexdigest()
            return cache.get(key,example['rgb'])
        # Check adapter parity on one TRAIN target before the first update.
        first=examples[0];f=features(first);coords=torch.tensor(first['points'],device='cuda',dtype=torch.float32)[None]*1024
        labels=torch.tensor(first['labels'],device='cuda',dtype=torch.int32)[None]
        model.eval();predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
        predictor.set_image(first['rgb'])
        with torch.no_grad():
            ours,scores=decode_candidates(model,f,(coords,labels))
            for multiple,selection in ((False,slice(0,1)),(True,slice(1,4))):
                _,reference_scores,low=predictor._predict(coords,labels,multimask_output=multiple,return_logits=True)
                maximum=float((ours[:,selection].clamp(-32,32)-low).abs().max())
                score_error=float((scores[:,selection]-reference_scores).abs().max())
                if maximum!=0 or score_error!=0:raise ValueError('Initial SAM adapter parity failed')
                parity.append({'multiple':multiple,'low_logit_max_abs':maximum,'score_max_abs':score_error})
        del predictor,ours,scores,low,reference_scores,f
        def snapshot():
            return {'model_id':MODEL_ID,'plan_sha256':plan_hash,'code_sha256':plan['code_sha256'],
                'completed_steps':completed,'heads':{n:getattr(model,n).state_dict() for n in ('sam_prompt_encoder','sam_mask_decoder')},
                'optimizer':optimizer.state_dict(),'torch_rng':torch.get_rng_state(),'cuda_rng':torch.cuda.get_rng_state(),
                'base_checkpoint_sha256':plan['checkpoint_sha256'],'losses':losses,'exposure':dict(exposure),
                'elapsed_seconds':elapsed_base+time.perf_counter()-started,'checkpoints':checkpoints}
        if resume:
            _,state,_=latest_slot(assets,plan_hash,plan['code_sha256'],MODEL_ID,max_steps=plan['steps'])
            for name,values in state['heads'].items():getattr(model,name).load_state_dict(values)
            optimizer.load_state_dict(state['optimizer']);completed=state['completed_steps'];losses=state['losses']
            exposure.update(state['exposure']);elapsed_base=state['elapsed_seconds'];checkpoints=state['checkpoints']
            torch.set_rng_state(state['torch_rng']);torch.cuda.set_rng_state(state['cuda_rng'])
        sampler=photo_balanced_indices(rows,plan['seed'])
        for _ in range(completed):next(sampler)
        save_slot(assets,'resume-a.pt',snapshot())
        for step in range(completed,plan['steps']):
            budget();prepare_heads(model);example=examples[next(sampler)];f=features(example)
            points=training_prompt(example,plan['seed'],step)
            optimizer.zero_grad(set_to_none=True)
            logits,scores=decode_candidates(model,f,points)
            loss=adaptation_loss(logits,scores,example['small'])
            if not torch.isfinite(loss):raise ValueError('Nonfinite loss')
            loss.backward()
            parameters=[p for p in model.parameters() if p.grad is not None]
            if not parameters or not torch.stack([torch.isfinite(p.grad).all() for p in parameters]).all():
                raise ValueError('Invalid gradients')
            if any(p.grad is not None for p in model.image_encoder.parameters()):raise ValueError('Frozen encoder received gradients')
            torch.nn.utils.clip_grad_norm_(parameters,1.,error_if_nonfinite=True)
            optimizer.step();completed=step+1;exposure[example['row']['object_id']]+=1
            if completed%32==0 or completed==1:
                losses.append({'step':completed,'loss':float(loss.detach()),'object_id':example['row']['object_id'],
                               'positive_prompts':int((points[1]==1).sum()),'negative_prompts':int((points[1]==0).sum())})
            if completed%128==0:
                save_slot(assets,'resume-a.pt' if (completed//128)%2 else 'resume-b.pt',snapshot())
                progress={'completed_steps':completed,'target_steps':plan['steps'],'seed':plan['seed'],
                          'last_logged_loss':losses[-1]['loss'],'elapsed_seconds':elapsed_base+time.perf_counter()-started}
                temporary=assets/'progress.tmp';temporary.write_text(json.dumps(progress),encoding='utf-8');temporary.replace(assets/'progress.json')
                print(json.dumps(progress),flush=True)
            if completed in plan['milestones']:
                path=assets/('heads-step'+str(completed)+'.pt')
                with path.open('xb') as stream:torch.save({'model_id':MODEL_ID,'completed_steps':completed,
                    'base_checkpoint_sha256':plan['checkpoint_sha256'],
                    'heads':{n:getattr(model,n).state_dict() for n in ('sam_prompt_encoder','sam_mask_decoder')}},stream)
                checkpoints.append({'step':completed,'path':str(path),'sha256':sha256(path)})
        final_frozen=parameter_digest(model,False);final_heads=parameter_digest(model,True)
        if initial_frozen!=final_frozen or initial_heads==final_heads:raise ValueError('Frozen/head contract failed')
        final_path=save_slot(assets,'last.pt',snapshot(),replace=False)
        restored=torch.load(final_path,map_location='cpu',weights_only=True)
        for name,values in restored['heads'].items():
            if any(not torch.equal(v,getattr(model,name).state_dict()[k].cpu()) for k,v in values.items()):
                raise ValueError('Checkpoint roundtrip differs')
        status='complete'
    except Exception as exc:
        error=type(exc).__name__+': '+str(exc)
        # The alternating resume slots remain intact on interruption.
    finally:
        if cache:cache.clear()
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'model_id':MODEL_ID,'plan_sha256':plan_hash,'completion':status,'error':error,'completed_steps':completed,
        'seed':plan['seed'],'losses':losses,'exposure':dict(exposure),'checkpoints':checkpoints,'initial_parity':parity,
        'frozen_parameters_unchanged':initial_frozen is not None and initial_frozen==final_frozen,
        'heads_changed':initial_heads is not None and initial_heads!=final_heads,
        'checkpoint':str(final_path) if final_path else None,'checkpoint_sha256':sha256(final_path) if final_path else None,
        'base_checkpoint_sha256':plan['checkpoint_sha256'],'wall_seconds':elapsed_base+time.perf_counter()-started,
        'peak_host_wset_bytes':getattr(process.memory_info(),'peak_wset',None),'peak_cuda_bytes':torch.cuda.max_memory_allocated(),
        'train_objects':len(rows),'train_photos':len({r['source_sha256'] for r in rows}),
        'validation_pixels_opened':False,'test_pixels_opened':False,'trainable_parameters':4221329,
        'limits':['Small, imbalanced TRAIN corpus. No broad quality claim.',
                  'Different seeds specify sampling/prompts from identical pretrained weights.',
                  'Raw encoder features cached; trainable projections recomputed with gradients.']}
    write_json(output,result);return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan',type=Path);parser.add_argument('output',type=Path);parser.add_argument('--resume',action='store_true')
    args=parser.parse_args();result=run(args.plan,args.output,args.resume)
    print(json.dumps({'completion':result['completion'],'steps':result['completed_steps'],'error':result['error']}),flush=True)
    raise SystemExit(0 if result['completion']=='complete' else 1)
