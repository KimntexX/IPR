"""Bounded CPU/CUDA FP32 contract and speed probe on synthetic inputs only."""
import argparse
import datetime
import os
from pathlib import Path
import time

os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG', ':4096:8')
import torch
from click_segmentation import sha256, write_json
from prompted_conv_segmenter import PromptedConvSegmenter, prompt_maps, segmentation_loss


def run(output):
    output = Path(output)
    if output.exists():
        raise FileExistsError(output)
    result = {'schema_version':1, 'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
              'probe_sha256':sha256(__file__), 'model_code_sha256':sha256(Path(__file__).with_name('prompted_conv_segmenter.py')),
              'torch':torch.__version__, 'cuda_build':torch.version.cuda,
              'cuda_available':torch.cuda.is_available(), 'precision':'float32, TF32 disabled',
              'data':'Synthetic RGB only; no user photos or weights downloaded',
              'tolerances':{'forward_atol':2e-5, 'forward_rtol':1e-3, 'gradient_atol':1e-6, 'gradient_rtol':1e-3},
              'qualification_complete':False, 'errors':[]}
    if not torch.cuda.is_available():
        result['errors'].append('CUDA unavailable');write_json(output,result);return result
    torch.set_num_threads(1)
    torch.manual_seed(1729)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cudnn.benchmark = False
    torch.cuda.reset_peak_memory_stats()
    cpu = PromptedConvSegmenter()
    gpu = PromptedConvSegmenter().cuda()
    gpu.load_state_dict(cpu.state_dict())
    image = torch.rand(1,3,512,512)
    guides = prompt_maps([[.4,.4],[.8,.8]],[1,0],512,512)
    target = torch.zeros(1,1,512,512,dtype=torch.uint8)
    target[:,:,150:300,160:310]=255;target[:,:,:20]=128
    data_gpu = [t.cuda() for t in (image,guides,target)]
    try:
        torch.use_deterministic_algorithms(True)
        with torch.inference_mode():
            expected = cpu(image,guides)
            actual = gpu(data_gpu[0],data_gpu[1]).cpu()
        result['forward_max_abs_error'] = float((expected-actual).abs().max())
        result['forward_matches'] = bool(torch.allclose(expected,actual,atol=2e-5,rtol=1e-3))
        segmentation_loss(cpu(image,guides),target,guides).backward()
        try:
            segmentation_loss(gpu(data_gpu[0],data_gpu[1]),data_gpu[2],data_gpu[1]).backward()
            result['strict_deterministic_backward'] = True
        except RuntimeError as exc:
            result['strict_deterministic_backward'] = False
            result['strict_backward_error'] = str(exc)
            gpu.zero_grad(set_to_none=True)
            # Diagnose the same mathematical model without a deterministic guarantee.
            # This does not authorize changing the running CPU study or future plans.
            torch.use_deterministic_algorithms(False)
            segmentation_loss(gpu(data_gpu[0],data_gpu[1]),data_gpu[2],data_gpu[1]).backward()
        grad_errors=[];matches=[]
        for a,b in zip(cpu.parameters(),gpu.parameters()):
            if a.grad is None or b.grad is None or not torch.isfinite(b.grad).all():
                raise ValueError('Missing or nonfinite CUDA gradient')
            grad_errors.append(float((a.grad-b.grad.cpu()).abs().max()))
            matches.append(bool(torch.allclose(a.grad,b.grad.cpu(),atol=1e-6,rtol=1e-3)))
        result['gradient_max_abs_error'] = max(grad_errors)
        result['gradients_match'] = all(matches)
        optimizer = torch.optim.Adam(gpu.parameters(),lr=.001)
        optimizer.step()
        result['optimizer_step_finite'] = all(bool(torch.isfinite(p).all()) for p in gpu.parameters())
        gpu.eval()
        with torch.inference_mode():
            for _ in range(3):gpu(data_gpu[0],data_gpu[1])
            torch.cuda.synchronize()
            samples=[]
            for _ in range(5):
                start=time.perf_counter();gpu(data_gpu[0],data_gpu[1]);torch.cuda.synchronize()
                samples.append(time.perf_counter()-start)
        result['warm_forward_seconds'] = samples
        result['peak_cuda_allocated_bytes'] = torch.cuda.max_memory_allocated()
        result['peak_cuda_reserved_bytes'] = torch.cuda.max_memory_reserved()
        result['gpu'] = torch.cuda.get_device_name()
        result['qualification_complete'] = result['forward_matches'] and result['gradients_match'] and result['optimizer_step_finite']
        result['shared_runner_strict_mode_ready'] = result['qualification_complete'] and result['strict_deterministic_backward']
    except Exception as exc:
        result['errors'].append(type(exc).__name__+': '+str(exc))
    write_json(output,result)
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('output',type=Path)
    result=run(parser.parse_args().output)
    print({k:result.get(k) for k in ['qualification_complete','shared_runner_strict_mode_ready','errors']})
