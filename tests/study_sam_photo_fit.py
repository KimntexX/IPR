"""T1: 128 head-only updates on two existing TRAIN masks; no validation/test reads."""
import argparse
import datetime
import hashlib
import inspect
import json
import os
from pathlib import Path
import time
os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG',':4096:8')
import numpy as np
import psutil
from PIL import Image
import torch
import torch.nn.functional as F
from filelock import FileLock
from click_segmentation import sha256,write_json,read_rgb,validate_reference,metrics
from sam_adaptation import prepare_heads
from sam_photo_fit import decode_candidates,adaptation_loss,portable_metrics
from conv_fit_checkpoints import save_slot,latest_slot

MODEL_ID='ipr-sam2-tiny-headfit-v001'
SOURCES=('study_sam_photo_fit.py','sam_photo_fit.py','sam_adaptation.py','conv_fit_checkpoints.py',
         'click_segmentation.py','run_conv_campaign.py')


def source_hashes():
    return {n:sha256(Path(__file__).with_name(n)) for n in SOURCES}


def parameter_digest(model,trainable):
    digest=hashlib.sha256()
    for name,p in model.named_parameters():
        if p.requires_grad==trainable:
            digest.update(name.encode());digest.update(p.detach().cpu().numpy().tobytes())
    return digest.hexdigest()


def run(plan_path,output,resume=False):
    plan_path,output=Path(plan_path),Path(output)
    if output.exists():raise FileExistsError(output)
    plan=json.loads(plan_path.read_text(encoding='utf-8'));codes=source_hashes()
    if (codes!=plan['code_sha256'] or sha256(plan['checkpoint'])!=plan['checkpoint_sha256']
            or sha256(plan['manifest'])!=plan['manifest_sha256'] or plan['steps']!=128):
        raise ValueError('Frozen experiment differs')
    rows=json.loads(Path(plan['manifest']).read_text(encoding='utf-8'))['objects']
    selected=[next(r for r in rows if r['object_id']==key) for key in plan['object_ids']]
    if (len(selected)!=2 or len(set(plan['object_ids']))!=2
            or any(r['split']!='train' for r in selected)
            or len({r['source_sha256'] for r in selected})!=1):
        raise ValueError('Two different targets on one TRAIN source required')
    assets=Path(plan['assets']).resolve();root=(Path.cwd()/'build-patch_detection').resolve()
    if assets==root or not assets.is_relative_to(root):raise ValueError('Unsafe run directory')
    if resume:
        if not assets.is_dir() or (assets/'last.pt').exists():raise ValueError('Cannot resume missing/completed run')
    else:assets.mkdir(exist_ok=False)
    with FileLock(str(assets/'run.lock'),timeout=0):
        return fit(plan,sha256(plan_path),codes,selected,assets,output,resume)


def fit(plan,plan_hash,codes,rows,assets,output,resume):
    from sam2.build_sam import build_sam2
    from sam2.sam2_image_predictor import SAM2ImagePredictor
    import sam2
    started=time.perf_counter();elapsed_base=0.;completed=0;losses=[];evaluations={};parity=[]
    initial_frozen=initial_heads=final_frozen=final_heads=None
    status,error,final_path='complete',None,None;resume_errors=[];prepare=None
    torch.set_num_threads(2);torch.manual_seed(plan['seed']);torch.use_deterministic_algorithms(True)
    if not torch.cuda.is_available():raise ValueError('CUDA unavailable')
    torch.backends.cuda.matmul.allow_tf32=False;torch.backends.cudnn.allow_tf32=False
    process=psutil.Process()
    def budget():
        if Path(plan['cancel_flag']).exists():raise InterruptedError('Cancelled')
        if elapsed_base+time.perf_counter()-started>600 or time.time()>=plan['deadline_unix']:
            raise TimeoutError('T1 budget reached')
        if psutil.virtual_memory().percent>=92 or process.memory_info().rss>3*1024**3:
            raise MemoryError('Host memory budget reached')
        if torch.cuda.memory_allocated()>4*1024**3:raise MemoryError('CUDA allocation budget reached')
    try:
        budget()
        if sha256(rows[0]['image'])!=rows[0]['source_sha256']:raise ValueError('Source changed')
        rgb,metadata=read_rgb(rows[0]['image'],max(rows[0]['oriented_size']))
        if list(rgb.shape[1::-1])!=rows[0]['oriented_size']:raise ValueError('Need native oriented RGB')
        model=build_sam2('configs/sam2.1/sam2.1_hiera_t.yaml',plan['checkpoint'],device='cuda',apply_postprocessing=False)
        if (sha256(inspect.getfile(type(model)))!=plan['sam_base_source_sha256']
                or sha256(inspect.getfile(SAM2ImagePredictor))!=plan['sam_predictor_source_sha256']
                or sha256(Path(sam2.__file__).parent/'configs/sam2.1/sam2.1_hiera_t.yaml')!=plan['sam_config_sha256']):
            raise ValueError('Frozen SAM implementation/configuration differs')
        predictor=SAM2ImagePredictor(model,max_hole_area=0,max_sprinkle_area=0)
        predictor.set_image(rgb)
        with torch.no_grad():features=model.image_encoder(predictor._transforms(rgb)[None].cuda())['backbone_fpn']
        examples=[]
        for row in rows:
            budget()
            if sha256(row['truth'])!=row['truth_sha256']:raise ValueError('Mask changed')
            with Image.open(row['truth']) as image:target=np.array(image)
            validate_reference(target,row['points'],row['labels'])
            h,w=target.shape
            pixels=np.array(row['points'])*[w,h]
            _,coords,labels,_=predictor._prep_prompts(pixels,row['labels'],None,None,True)
            expected=torch.tensor(pixels,dtype=torch.float32,device='cuda')
            expected[...,0]/=w;expected[...,1]/=h;expected*=1024
            if not torch.equal(expected[None],coords):raise ValueError('Coordinate mapping differs')
            tiny=F.interpolate(torch.from_numpy(target.copy())[None,None].float(),size=(256,256),mode='nearest-exact').to(torch.uint8).cuda()
            with torch.no_grad():
                ours,scores=decode_candidates(model,features,(coords,labels))
                errors=[]
                for multiple,selection in ((False,slice(0,1)),(True,slice(1,4))):
                    native,reference_scores,low=predictor._predict(coords,labels,multimask_output=multiple,return_logits=True)
                    errors.append({'multiple':multiple,'low_logits_max_abs':float((ours[:,selection].clamp(-32,32)-low).abs().max()),
                                   'scores_max_abs':float((scores[:,selection]-reference_scores).abs().max())})
                    own_native=F.interpolate(ours[:,selection],size=(h,w),mode='bilinear',align_corners=False)
                    errors[-1]['native_logits_max_abs']=float((own_native-native).abs().max())
                    del native,own_native,low
                if any(any(v!=0 for k,v in e.items() if k!='multiple') for e in errors):
                    raise ValueError('Initial adapter parity is not exact')
            parity.append({'object_id':row['object_id'],'coordinates_exact':True,'comparisons':errors})
            examples.append({'target':target,'small':tiny,'points':(coords,labels),'row':row})
        del rgb,predictor
        prepare=prepare_heads(model)
        initial_frozen=parameter_digest(model,False);initial_heads=parameter_digest(model,True)
        optimizer=torch.optim.AdamW([p for p in model.parameters() if p.requires_grad],lr=1e-5,weight_decay=.01)
        def evaluate(label):
            records=[]
            model.eval()
            with torch.no_grad():
                for example in examples:
                    budget();logits,scores=decode_candidates(model,features,example['points'])
                    chosen=int(scores.argmax(dim=1)[0])
                    native=F.interpolate(logits[:,chosen:chosen+1],size=example['target'].shape,mode='bilinear',align_corners=False)[0,0]
                    prediction=(native>0).cpu().numpy();target=example['target'];valid=target!=128
                    row=example['row'];xy=(np.array(row['points'])*[target.shape[1],target.shape[0]]).astype(int)
                    clicks=all(bool(prediction[y,x])==bool(v) for (x,y),v in zip(xy,row['labels']))
                    path=assets/(label+'-'+row['object_id']+'.png')
                    with path.open('xb') as stream:Image.fromarray(prediction.astype(np.uint8)*255).save(stream,format='PNG')
                    records.append({'object_id':row['object_id'],'scores':scores[0].tolist(),'chosen_index':chosen,
                        'clicks_respected':clicks,'native_metrics':portable_metrics(metrics(prediction,target==255,valid,boundary_radius=2)),
                        'mask':str(path),'mask_sha256':sha256(path),'selection':'highest score among single plus three masks, no truth selection'})
            return records
        def snapshot():
            return {'model_id':MODEL_ID,'plan_sha256':plan_hash,'code_sha256':codes,'completed_steps':completed,
                'heads':{n:getattr(model,n).state_dict() for n in ('sam_prompt_encoder','sam_mask_decoder')},
                'base_checkpoint_sha256':plan['checkpoint_sha256'],'optimizer':optimizer.state_dict(),
                'torch_rng':torch.get_rng_state(),'cuda_rng':torch.cuda.get_rng_state(),
                'losses':losses,'evaluations':evaluations,'parity':parity,
                'elapsed_seconds':elapsed_base+time.perf_counter()-started}
        if resume:
            _,state,resume_errors=latest_slot(assets,plan_hash,codes,MODEL_ID,max_steps=128)
            for n,values in state['heads'].items():getattr(model,n).load_state_dict(values)
            optimizer.load_state_dict(state['optimizer']);completed=state['completed_steps']
            losses=state['losses'];evaluations=state['evaluations'];elapsed_base=state['elapsed_seconds']
            torch.set_rng_state(state['torch_rng']);torch.cuda.set_rng_state(state['cuda_rng'])
        else:
            evaluations['0']=evaluate('initial');save_slot(assets,'resume-a.pt',snapshot())
        for step in range(completed,128):
            budget();prepare_heads(model);example=examples[plan['order'][step%2]]
            optimizer.zero_grad(set_to_none=True)
            logits,scores=decode_candidates(model,features,example['points'])
            loss=adaptation_loss(logits,scores,example['small'])
            if not torch.isfinite(loss):raise ValueError('Nonfinite loss')
            loss.backward()
            params=[p for p in model.parameters() if p.grad is not None]
            if not params or not torch.stack([torch.isfinite(p.grad).all() for p in params]).all():raise ValueError('Nonfinite gradient')
            if any(p.grad is not None for p in model.image_encoder.parameters()):raise ValueError('Encoder gradient leaked')
            checks={name:p.grad is not None and bool((p.grad!=0).any()) for name,p in (
                ('positive_point',model.sam_prompt_encoder.point_embeddings[1].weight),
                ('mask_tokens',model.sam_mask_decoder.mask_tokens.weight),
                ('quality_head',model.sam_mask_decoder.iou_prediction_head.layers[-1].weight),
                ('high_res_projection',model.sam_mask_decoder.conv_s0.weight))}
            if not all(checks.values()):raise ValueError('Required branch has no gradient')
            optimizer.step();completed=step+1
            losses.append({'step':completed,'object_id':example['row']['object_id'],'loss':float(loss.detach()),'gradient_checks':checks})
            if completed%32==0:
                save_slot(assets,'resume-b.pt' if (completed//32)%2 else 'resume-a.pt',snapshot())
                progress={'completed_steps':completed,'seed':plan['seed'],'loss':losses[-1]['loss']}
                (assets/'progress.json').write_text(json.dumps(progress),encoding='utf-8');print(progress,flush=True)
        evaluations['128']=evaluate('final')
        final_frozen=parameter_digest(model,False);final_heads=parameter_digest(model,True)
        if initial_frozen!=final_frozen or initial_heads==final_heads:raise ValueError('Frozen/updated weight contract failed')
        if source_hashes()!=codes:raise ValueError('Source changed')
        final_path=save_slot(assets,'last.pt',snapshot(),replace=False)
        restored=torch.load(final_path,map_location='cpu',weights_only=True)
        if restored['completed_steps']!=128:raise ValueError('Final checkpoint unreadable')
        for name,values in restored['heads'].items():
            if any(not torch.equal(value,getattr(model,name).state_dict()[key].cpu()) for key,value in values.items()):raise ValueError('Saved head differs')
    except Exception as exc:
        status,error='incomplete',type(exc).__name__+': '+str(exc)
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'model_id':MODEL_ID,'plan_sha256':plan_hash,'code_sha256':codes,'completion':status,'error':error,
        'completed_steps':completed,'losses':losses,'training_evaluations':evaluations,'initial_parity':parity,
        'parameter_counts':prepare,'frozen_parameters_unchanged':initial_frozen is not None and initial_frozen==final_frozen,
        'heads_changed':initial_heads is not None and initial_heads!=final_heads,
        'checkpoint':str(final_path) if final_path else None,'checkpoint_sha256':sha256(final_path) if final_path else None,
        'checkpoint_is_heads_only':True,'checkpoint_reloaded_and_exact':status=='complete',
        'base_checkpoint_sha256':plan['checkpoint_sha256'],'resume_slot_errors':resume_errors,
        'wall_seconds_active':elapsed_base+time.perf_counter()-started,
        'peak_host_wset_bytes':getattr(process.memory_info(),'peak_wset',None),
        'peak_cuda_allocated_bytes':torch.cuda.max_memory_allocated(),
        'validation_pixels_opened':False,'test_pixels_opened':False,
        'limits':['Two-mask training fit and adapter contract only, not independent quality qualification',
                  'Same pretrained starting weights; seeds specify reversed presentation orders, not random model initializations',
                  'Loss supervises single token plus best multiple token; oracle used only for training loss',
                  'Native outputs are interpolated low-resolution logits, not a new native refinement stage']}
    write_json(output,result);return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan',type=Path);parser.add_argument('output',type=Path);parser.add_argument('--resume',action='store_true')
    args=parser.parse_args();result=run(args.plan,args.output,args.resume)
    print({k:result[k] for k in ('completion','completed_steps','error')},flush=True)
    raise SystemExit(0 if result['completion']=='complete' else 1)
