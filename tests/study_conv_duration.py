"""Frozen B5 duration and paired-sampling experiments; validation at final state."""
import argparse
from collections import Counter
import datetime
import json
import os
from pathlib import Path
import time

os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG', ':4096:8')
import psutil
import torch
from filelock import FileLock

from click_segmentation import sha256, write_json
from conv_fit_checkpoints import latest_slot, save_slot
from conv_segmentation_data import load_compact_example, materialize_example, photo_balanced_indices
from prompted_conv_segmenter import MODEL_ID, PromptedConvSegmenter, segmentation_loss
from segmentation_learning_preflight import audit_partition
from conv_sampling import batches
from conv_augmentation import augment

SOURCE_NAMES = ('study_conv_duration.py', 'conv_fit_checkpoints.py',
                'conv_segmentation_data.py', 'prompted_conv_segmenter.py',
                'segmentation_learning_preflight.py', 'click_segmentation.py', 'conv_sampling.py',
                'conv_augmentation.py', 'run_conv_campaign.py')


def source_hashes():
    return {name: sha256(Path(__file__).with_name(name)) for name in SOURCE_NAMES}


def batch_indices(rows, seed, completed_steps=0):
    """Replay only the deterministic CPU sampler when resuming; no model updates."""
    sampler = photo_balanced_indices(rows, seed)
    for _ in range(completed_steps * 2):
        next(sampler)
    while True:
        yield [next(sampler), next(sampler)]


def summarize(records):
    by_photo = {}
    for row in records:
        by_photo.setdefault(row['capture_id'], []).append(row['iou'])
    photos = {key: sum(values)/len(values) for key, values in by_photo.items()}
    return {'objects': records, 'photo_mean_iou': photos,
            'mean_object_iou': sum(r['iou'] for r in records)/len(records),
            'mean_photo_iou': sum(photos.values())/len(photos),
            'all_given_clicks_respected': all(r['clicks_respected'] for r in records)}


def evaluate(model, examples, rows, budget):
    records = []
    model.eval()
    with torch.inference_mode():
        for example, row in zip(examples, rows):
            budget()
            rgb, target, guides = (x.cuda() for x in materialize_example(example))
            logits = model(rgb, guides)
            if not torch.isfinite(logits).all():
                raise ValueError('Nonfinite evaluation')
            pred, truth, valid = logits >= 0, target == 255, target != 128
            intersection = int((pred & truth & valid).sum())
            union = int(((pred | truth) & valid).sum())
            positive, negative = guides[:, :1] == 1, guides[:, 1:] == 1
            records.append({'object_id': row['object_id'], 'capture_id': row['capture_id'],
                            'leakage_group': row['leakage_group'], 'intersection': intersection,
                            'union': union, 'iou': intersection/union,
                            'positive_count': int(positive.sum()), 'negative_count': int(negative.sum()),
                            'clicks_respected': bool((pred | ~positive).all() and (~pred | ~negative).all())})
    return summarize(records)


def run(plan_path, output, resume=False):
    plan_path, output = Path(plan_path), Path(output)
    if output.exists():
        raise FileExistsError('Use a new canonical result path')
    plan = json.loads(plan_path.read_text(encoding='utf-8'))
    codes = source_hashes()
    if (plan['model_id'] != MODEL_ID or plan['code_sha256'] != codes
            or plan['model_config_sha256'] != sha256(Path(__file__).with_name('segmentation_model.json'))):
        raise ValueError('Frozen model or source changed')
    if (plan['steps'] not in (1024, 8192, 40960) or plan['side'] != 512 or plan['batch_size'] != 2
            or plan['learning_rate'] not in (.0003, .0001)
            or plan.get('augmentation_mode', 'none') not in ('none', 'flip_translate')):
        raise ValueError('Unexpected duration experiment')
    if 'parent_checkpoint' in plan:
        parent = json.loads(Path(plan['parent_result']).read_text(encoding='utf-8'))
        if (sha256(plan['parent_result']) != plan['parent_result_sha256']
                or sha256(plan['parent_checkpoint']) != plan['parent_checkpoint_sha256']
                or parent['checkpoint_sha256'] != plan['parent_checkpoint_sha256']
                or parent['model_id'] != MODEL_ID or parent['completed_steps'] != plan.get('parent_steps', 8192)
                or parent['completion'] != 'complete'
                or parent['manifest_sha256'] != plan['manifest_sha256']
                or plan['sampling_mode'] not in ('photo', 'mixed_photo_object')):
            raise ValueError('Invalid paired continuation parent')
    manifest = Path(plan['manifest'])
    if sha256(manifest) != plan['manifest_sha256']:
        raise ValueError('Frozen manifest changed')
    rows = json.loads(manifest.read_text(encoding='utf-8'))['objects']
    if any(r['split'] not in ('train', 'validation') for r in rows):
        raise ValueError('Final test is forbidden')
    if not audit_partition(rows)['can_run_exploratory_training']:
        raise ValueError('Invalid partition')
    train = [r for r in rows if r['split'] == 'train']
    validation = [r for r in rows if r['split'] == 'validation']
    if len(train) != 47 or len({r['capture_id'] for r in train}) != 8 or len(validation) != 12:
        raise ValueError('Unexpected frozen corpus')
    assets = Path(plan['assets']).resolve()
    build = (Path.cwd()/'build-patch_detection').resolve()
    if assets == build or not assets.is_relative_to(build):
        raise ValueError('Run directory must stay inside this worktree build')
    if resume:
        if not assets.is_dir() or (assets/'last.pt').exists():
            raise ValueError('Missing or already completed run')
    else:
        assets.mkdir(exist_ok=False)
    with FileLock(str(assets/'run.lock'), timeout=0):
        return train_locked(plan, sha256(plan_path), codes, train, validation, assets, output, resume)


def train_locked(plan, plan_hash, codes, train, validation, assets, output, resume):
    if not torch.cuda.is_available():
        raise ValueError('CUDA unavailable')
    torch.set_num_threads(2)
    torch.manual_seed(plan['seed'])
    torch.use_deterministic_algorithms(True)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    process = psutil.Process()
    started, elapsed_base = time.perf_counter(), 0.
    completed, segments = 0, 1
    losses, evaluations, exposure, resume_errors = [], {}, Counter(), []
    final_validation, checkpoint = None, None
    status, error, validation_opened = 'complete', None, False

    def budget():
        if Path(plan['cancel_flag']).exists():
            raise InterruptedError('Cancelled by flag')
        if 'deadline_unix' in plan and time.time() >= plan['deadline_unix']:
            raise TimeoutError('Whole campaign deadline reached')
        if elapsed_base + time.perf_counter()-started > plan['max_seconds']:
            raise TimeoutError('Active-time budget reached')
        if psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 3*1024**3:
            raise MemoryError('Host memory budget reached')
        if torch.cuda.memory_allocated() > 4*1024**3:
            raise MemoryError('CUDA memory budget reached')

    def snapshot():
        return {'model_id': MODEL_ID, 'plan_sha256': plan_hash, 'code_sha256': codes,
                'completed_steps': completed, 'model': model.state_dict(),
                'optimizer': optimizer.state_dict(), 'losses': losses, 'train_evaluations': evaluations,
                'exposure': dict(exposure), 'torch_rng': torch.get_rng_state(),
                'cuda_rng': torch.cuda.get_rng_state(), 'segments': segments,
                'elapsed_seconds': elapsed_base + time.perf_counter()-started}

    try:
        budget()
        cache, examples = {}, []
        for row in train:
            budget()
            examples.append(load_compact_example(row, 512, cache))
        model = PromptedConvSegmenter().cuda()
        optimizer = torch.optim.Adam(model.parameters(), lr=plan['learning_rate'])
        if resume:
            _, state, resume_errors = latest_slot(assets, plan_hash, codes, MODEL_ID, max_steps=plan['steps'])
            model.load_state_dict(state['model'])
            optimizer.load_state_dict(state['optimizer'])
            completed, losses = state['completed_steps'], state['losses']
            evaluations, exposure = state['train_evaluations'], Counter(state['exposure'])
            elapsed_base, segments = state['elapsed_seconds'], state['segments']+1
            torch.set_rng_state(state['torch_rng'])
            torch.cuda.set_rng_state(state['cuda_rng'])
        else:
            if 'parent_checkpoint' in plan:
                state = torch.load(plan['parent_checkpoint'], map_location='cpu', weights_only=True)
                if state['model_id'] != MODEL_ID or state['completed_steps'] != plan.get('parent_steps', 8192):
                    raise ValueError('Unexpected parent checkpoint state')
                model.load_state_dict(state['model'])
                optimizer.load_state_dict(state['optimizer'])
                # Preserve Adam moments/step; override only the explicitly studied LR.
                for group in optimizer.param_groups:
                    group['lr'] = plan['learning_rate']
                torch.set_rng_state(state['torch_rng'])
                torch.cuda.set_rng_state(state['cuda_rng'])
            evaluations['0'] = evaluate(model, examples, train, budget)
            if 'parent_checkpoint' in plan:
                parent = json.loads(Path(plan['parent_result']).read_text(encoding='utf-8'))
                expected = {r['object_id']:r['iou'] for r in parent['train_evaluations'][str(plan.get('parent_steps', 8192))]['objects']}
                if any(r['iou'] != expected[r['object_id']] for r in evaluations['0']['objects']):
                    raise ValueError('Parent training metrics are not reproduced exactly')
            save_slot(assets, 'resume-a.pt', snapshot())
        sampling = (batches(train, plan['seed'], plan['sampling_mode'],
                            completed + plan.get('sampling_offset_steps', 0),
                            photo_offset_steps=plan.get('photo_offset_steps', 8192))
                    if 'sampling_mode' in plan else batch_indices(train, plan['seed'], completed))
        for step in range(completed, plan['steps']):
            budget()
            indices = next(sampling)
            batch = [materialize_example(examples[i]) for i in indices]
            transforms = []
            if plan.get('augmentation_mode', 'none') == 'flip_translate':
                for slot, example in enumerate(batch):
                    batch[slot], metadata = augment(example, plan['seed'], step + plan.get('augmentation_offset_steps', 0), slot)
                    transforms.append(metadata)
            rgb, target, guides = (torch.cat([item[k] for item in batch]).cuda() for k in range(3))
            model.train()
            optimizer.zero_grad(set_to_none=True)
            loss = segmentation_loss(model(rgb, guides), target, guides)
            if not torch.isfinite(loss):
                raise ValueError('Nonfinite loss')
            loss.backward()
            parameters = list(model.parameters())
            if any(p.grad is None for p in parameters):
                raise ValueError('Missing gradient')
            if not torch.stack([torch.isfinite(p.grad).all() for p in parameters]).all():
                raise ValueError('Nonfinite gradient')
            optimizer.step()
            completed = step+1
            identifiers = [train[i]['object_id'] for i in indices]
            exposure.update(identifiers)
            losses.append({'step': completed, 'object_ids': identifiers, 'loss': float(loss.detach()),
                           'learning_rate': optimizer.param_groups[0]['lr'], 'transforms': transforms})
            eval_steps = plan.get('evaluation_steps', [1024, 2048, 4096, 8192] + ([512] if plan['steps']==1024 else []))
            if completed in eval_steps or completed == plan['steps']:
                evaluations[str(completed)] = evaluate(model, examples, train, budget)
            if completed % 128 == 0:
                slot = 'resume-b.pt' if (completed//128) % 2 else 'resume-a.pt'
                save_slot(assets, slot, snapshot())
                progress = {'completed_steps': completed, 'seed': plan['seed'],
                            'loss': losses[-1]['loss'], 'active_seconds': elapsed_base+time.perf_counter()-started,
                            'train_evaluation_steps': list(evaluations), 'validation_pixels_opened': False}
                (assets/'progress.json').write_text(json.dumps(progress), encoding='utf-8')
                print(json.dumps(progress), flush=True)
        # The final model is fixed before any validation pixels are loaded.
        checkpoint = save_slot(assets, 'last.pt', snapshot(), replace=False)
        validation_examples = []
        for row in validation:
            budget()
            validation_opened = True
            validation_examples.append(load_compact_example(row, 512, cache))
        final_validation = evaluate(model, validation_examples, validation, budget)
        if source_hashes() != codes:
            raise RuntimeError('Source changed while training')
    except Exception as exc:
        status, error = 'incomplete', type(exc).__name__+': '+str(exc)
        # Never install an interrupted optimizer state over a durable slot.
    result = {'schema_version': 1, 'created_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
              'model_id': MODEL_ID, 'plan_sha256': plan_hash, 'manifest_sha256': plan['manifest_sha256'],
              'code_sha256': codes, 'completion': status, 'error': error, 'completed_steps': completed,
              'losses': losses, 'train_evaluations': evaluations, 'exposure_by_object': dict(exposure),
              'validation_last': final_validation, 'validation_pixels_opened': validation_opened,
              'validation_used_for_selection': False, 'final_test_opened': False,
              'wall_seconds_active': elapsed_base+time.perf_counter()-started,
              'resumed': resume, 'resume_slot_errors': resume_errors, 'segments': segments,
              'torch': str(torch.__version__), 'device': torch.cuda.get_device_name(),
              'peak_host_wset_bytes': getattr(process.memory_info(), 'peak_wset', None),
              'peak_cuda_allocated_bytes': torch.cuda.max_memory_allocated(),
              'checkpoint': str(checkpoint) if checkpoint else None,
              'checkpoint_sha256': sha256(checkpoint) if checkpoint else None,
              'sampling_mode': plan.get('sampling_mode', 'photo'),
              'parent_checkpoint_sha256': plan.get('parent_checkpoint_sha256'),
              'learning_rate': plan['learning_rate'], 'augmentation_mode': plan.get('augmentation_mode', 'none'),
              'deadline_unix': plan.get('deadline_unix'),
              'limits': ['Exposed development validation, no independent qualification',
                         'Same unchanged architecture/loss and frozen annotations; no best checkpoint selection',
                         'Augmentation only on train when declared; initialization fixed by campaign plan; no production integration']}
    write_json(output, result)
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--resume', action='store_true')
    args = parser.parse_args()
    result = run(args.plan, args.output, args.resume)
    print({key: result[key] for key in ('completion', 'completed_steps', 'error')}, flush=True)
    raise SystemExit(0 if result['completion'] == 'complete' else 1)
