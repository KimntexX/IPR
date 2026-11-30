"""Frozen, bounded convolutional B5 learning pilot; no final-test access."""
import argparse
import datetime
import json
import os
from pathlib import Path
import time
import psutil
import torch

from click_segmentation import sha256, write_json
from conv_segmentation_data import load_compact_example, materialize_example, photo_balanced_indices
from prompted_conv_segmenter import MODEL_ID, PromptedConvSegmenter, segmentation_loss
from segmentation_learning_preflight import audit_partition


def evaluate(model, examples, rows, device='cpu'):
    records = []
    model.eval()
    with torch.inference_mode():
        for row, example in zip(rows, examples):
            rgb, truth, guides = materialize_example(example)
            rgb, truth, guides = (t.to(device) for t in (rgb, truth, guides))
            logits = model(rgb, guides)
            if not torch.isfinite(logits).all():
                raise ValueError('Nonfinite validation output')
            valid, target, prediction = truth != 128, truth == 255, logits >= 0
            intersection = int((prediction & target & valid).sum())
            union = int(((prediction | target) & valid).sum())
            records.append({'object_id': row['object_id'], 'capture_id': row['capture_id'],
                            'leakage_group': row['leakage_group'], 'intersection': intersection,
                            'union': union, 'iou_512_letterbox': intersection/union if union else None})
    return records


def run(plan_path, output):
    started = time.perf_counter()
    plan_path, output = Path(plan_path), Path(output)
    if output.exists():
        raise FileExistsError(output)
    plan = json.loads(plan_path.read_text(encoding='utf-8'))
    manifest = Path(plan['manifest'])
    if sha256(manifest) != plan['manifest_sha256']:
        raise ValueError('Frozen manifest changed')
    rows = json.loads(manifest.read_text(encoding='utf-8'))['objects']
    if any(r['split'] not in ('train', 'validation') for r in rows):
        raise ValueError('No final-test input allowed')
    if not audit_partition(rows)['can_run_exploratory_training']:
        raise ValueError('Independent reviewed groups required')
    config_path = Path(__file__).with_name('segmentation_model.json')
    if plan['model_id'] != MODEL_ID or plan['model_config_sha256'] != sha256(config_path):
        raise ValueError('Model architecture/configuration differs from the frozen plan')
    if not 1 <= plan['steps'] <= 2048 or not 1 <= plan['threads'] <= 4 or plan['side'] != 512:
        raise ValueError('Pilot budget exceeded')
    device = plan['device']
    if device not in ('cpu', 'cuda'):
        raise ValueError('Expected explicit CPU or CUDA device')
    if device == 'cuda' and not torch.cuda.is_available():
        raise ValueError('CUDA is unavailable in this environment')
    os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG', ':4096:8')
    code_hashes = {n: sha256(Path(__file__).with_name(n)) for n in
                   ['study_conv_segmentation.py', 'conv_segmentation_data.py', 'prompted_conv_segmenter.py']}
    if code_hashes != plan['code_sha256']:
        raise ValueError('Code differs from the frozen plan')
    assets = Path(plan['asset_directory'])
    assets.mkdir(exist_ok=False)
    torch.set_num_threads(plan['threads'])
    torch.manual_seed(plan['seed'])
    torch.use_deterministic_algorithms(True)
    if device == 'cuda':
        torch.backends.cuda.matmul.allow_tf32 = False
        torch.backends.cudnn.allow_tf32 = False
    process = psutil.Process()
    losses, evaluations = [], {}
    model = optimizer = None
    trained_objects = []
    status, error, checkpoint = 'complete', None, None

    def check_budget():
        if Path(plan['cancel_flag']).exists():
            raise InterruptedError('Cancelled by flag')
        if time.perf_counter()-started > plan['max_wall_seconds']:
            raise TimeoutError('Wall-time budget reached')
        if process.memory_info().rss > plan['max_rss_bytes'] or psutil.virtual_memory().percent >= 92:
            raise MemoryError('Memory budget reached')

    try:
        check_budget()
        train = [r for r in rows if r['split'] == 'train']
        validation = [r for r in rows if r['split'] == 'validation']
        cache = {}
        train_examples, validation_examples = [], []
        for source, destination in [(train, train_examples), (validation, validation_examples)]:
            for row in source:
                check_budget()
                destination.append(load_compact_example(row, plan['side'], cache))
        model = PromptedConvSegmenter(width=24).to(device)
        optimizer = torch.optim.Adam(model.parameters(), lr=plan['learning_rate'])
        evaluations['initial'] = evaluate(model, validation_examples, validation, device)
        sampler = photo_balanced_indices(train, plan['seed'])
        for step in range(plan['steps']):
            check_budget()
            i = next(sampler)
            rgb, truth, guides = materialize_example(train_examples[i])
            rgb, truth, guides = (t.to(device) for t in (rgb, truth, guides))
            model.train()
            optimizer.zero_grad(set_to_none=True)
            loss = segmentation_loss(model(rgb, guides), truth, guides)
            if not torch.isfinite(loss):
                raise ValueError('Nonfinite training loss')
            loss.backward()
            if any(p.grad is None or not torch.isfinite(p.grad).all() for p in model.parameters()):
                raise ValueError('Missing/nonfinite training gradients')
            optimizer.step()
            trained_objects.append(train[i]['object_id'])
            losses.append({'step': step+1, 'object_id': train[i]['object_id'],
                           'capture_id': train[i]['capture_id'], 'loss': float(loss.detach()),
                           'wall_seconds': time.perf_counter()-started})
            if (step+1) % 32 == 0 or step == 0:
                print('step', step+1, 'loss', round(losses[-1]['loss'], 5), flush=True)
                (assets/'progress.json').write_text(json.dumps({'completed_steps':len(losses),
                    'wall_seconds':time.perf_counter()-started,'loss':losses[-1]['loss']}),encoding='utf-8')
            if (step+1) in plan['evaluation_steps']:
                evaluations[str(step+1)] = evaluate(model, validation_examples, validation, device)
        evaluations['last'] = evaluate(model, validation_examples, validation, device)
        evaluations['train_last'] = evaluate(model, train_examples, train, device)
        if any(sha256(Path(__file__).with_name(n)) != digest for n,digest in code_hashes.items()):
            raise RuntimeError('Source code changed while the experiment ran')
    except Exception as exc:
        status, error = 'incomplete', type(exc).__name__+': '+str(exc)
    if model is not None and optimizer is not None:
        checkpoint = assets/'pilot-last.pt'
        with checkpoint.open('xb') as stream:
            torch.save({'model': model.state_dict(), 'optimizer': optimizer.state_dict(),
                        'model_id': MODEL_ID,
                        'completed_steps': len(losses), 'torch_rng': torch.get_rng_state(),
                        'seed': plan['seed'], 'manifest_sha256': plan['manifest_sha256']}, stream)
    result = {'schema_version': 1, 'created_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
              'completion': status, 'error': error, 'plan_sha256': sha256(plan_path),
              'manifest_sha256': sha256(manifest), 'torch': torch.__version__, 'device': device,
              'model_id': MODEL_ID,
              'code_sha256': code_hashes,
              'training_started': bool(losses), 'completed_steps': len(losses), 'steps': losses,
              'trained_unique_objects': len(set(trained_objects)), 'validation': evaluations,
              'wall_seconds': time.perf_counter()-started,
              'peak_process_wset_bytes': getattr(process.memory_info(), 'peak_wset', None),
              'checkpoint': str(checkpoint) if checkpoint else None,
              'checkpoint_sha256': sha256(checkpoint) if checkpoint else None,
              'validation_used_for_selection': False, 'final_test_opened': False,
              'limits': ['Exploratory pilot on a small reviewed corpus, no broad generalization conclusion',
                         'Validation IoU is on the 512 letterbox grid, not native and not comparable to earlier SAM scores',
                         'No hyperparameter or checkpoint selection from validation',
                         'Last checkpoint fixed in advance, no production integration']}
    write_json(output, result)
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan', type=Path); parser.add_argument('output', type=Path)
    args = parser.parse_args()
    result = run(args.plan, args.output)
    print(json.dumps({k: result[k] for k in ['completion', 'completed_steps', 'error', 'wall_seconds']}))
    raise SystemExit(0 if result['completion'] == 'complete' else 1)
