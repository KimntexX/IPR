"""Synthetic CUDA forward/backward feasibility; no source photos or optimizer updates."""
import argparse
import datetime
import inspect
import json
from pathlib import Path
import time
import importlib.metadata

import psutil
import torch
import torch.nn.functional as F
from click_segmentation import sha256, write_json
from sam_adaptation import prepare_heads


def run(checkpoint, output):
    checkpoint, output = Path(checkpoint), Path(output)
    if output.exists():
        raise FileExistsError(output)
    if not checkpoint.is_file() or not torch.cuda.is_available():
        raise ValueError('Local authorized checkpoint and CUDA are required')
    if psutil.virtual_memory().percent >= 92:
        raise MemoryError('Global memory budget exceeded')
    from sam2.build_sam import build_sam2
    started = time.perf_counter()
    torch.set_num_threads(2)
    torch.manual_seed(1729)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    model = build_sam2('configs/sam2.1/sam2.1_hiera_t.yaml', str(checkpoint.resolve()),
                       device='cuda', apply_postprocessing=False)
    preparation = prepare_heads(model)
    # Freeze encoder only. Decoder projections must run WITH gradients; do not
    # cache model.forward_image() under no_grad, which would silently freeze them.
    with torch.no_grad():
        features = model.image_encoder(torch.zeros(1, 3, 1024, 1024, device='cuda'))['backbone_fpn']
        embedding = features[-1] + model.no_mem_embed.reshape(1, -1, 1, 1)
    high_res = [model.sam_mask_decoder.conv_s0(features[0]), model.sam_mask_decoder.conv_s1(features[1])]
    points = (torch.tensor([[[512., 512.]]], device='cuda'),
              torch.tensor([[1]], device='cuda', dtype=torch.int32))
    sparse, dense = model.sam_prompt_encoder(points=points, boxes=None, masks=None)
    masks, scores, _, _ = model.sam_mask_decoder(
        image_embeddings=embedding, image_pe=model.sam_prompt_encoder.get_dense_pe(),
        sparse_prompt_embeddings=sparse, dense_prompt_embeddings=dense,
        multimask_output=True, repeat_image=False, high_res_features=high_res)
    yy, xx = torch.meshgrid(torch.arange(masks.shape[-2], device='cuda'),
                            torch.arange(masks.shape[-1], device='cuda'), indexing='ij')
    truth = (((xx-128)**2+(yy-128)**2)<48**2)[None, None].expand_as(masks)
    with torch.no_grad():
        binary = masks >= 0
        iou = (binary & truth).sum((-2,-1))/(binary | truth).sum((-2,-1)).clamp_min(1)
    loss = F.binary_cross_entropy_with_logits(masks, truth.float()) + F.mse_loss(scores, iou)
    if not torch.isfinite(loss):
        raise ValueError('Nonfinite synthetic loss')
    loss.backward()
    checks = {}
    for name, parameter in (
        ('mask_tokens', model.sam_mask_decoder.mask_tokens.weight),
        ('positive_point_embedding', model.sam_prompt_encoder.point_embeddings[1].weight),
        ('high_resolution_projection', model.sam_mask_decoder.conv_s0.weight)):
        checks[name] = parameter.grad is not None and bool(torch.isfinite(parameter.grad).all()) and bool((parameter.grad != 0).any())
    assert not any(p.grad is not None for p in model.image_encoder.parameters())
    torch.cuda.synchronize()
    result = {'schema_version':1, 'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'checkpoint':str(checkpoint.resolve()), 'checkpoint_sha256':sha256(checkpoint),
        'tool_sha256':sha256(__file__), 'adaptation_source_sha256':sha256(Path(__file__).with_name('sam_adaptation.py')),
        'sam_base_source_sha256':sha256(inspect.getfile(type(model))),
        'torch':str(torch.__version__), 'sam2_version':importlib.metadata.version('SAM-2'),
        'device':torch.cuda.get_device_name(), 'precision':'FP32, TF32 off', **preparation,
        'gradient_checks':checks, 'image_encoder_gradients_absent':True,
        'mask_shape':list(masks.shape),'quality_shape':list(scores.shape),'synthetic_loss':float(loss.detach()),
        'wall_seconds':time.perf_counter()-started,'peak_cuda_allocated_bytes':torch.cuda.max_memory_allocated(),
        'peak_host_wset_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),
        'optimizer_updates':0,'training_started':False,'source_image_pixels_opened':False,'test_pixels_opened':False,
        'limits':['Synthetic feasibility only, no quality or training-time qualification',
                  'Some prompt/decoder branches are unused with one positive and no mask prompt',
                  'Future cache must keep raw encoder features or freeze projections explicitly'],
        'all_checked_gradients_finite_nonzero':all(checks.values())}
    model.zero_grad(set_to_none=True)
    write_json(output,result)
    return result


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkpoint',type=Path)
    parser.add_argument('output',type=Path)
    args=parser.parse_args()
    print(json.dumps(run(args.checkpoint,args.output),indent=2))
