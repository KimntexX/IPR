"""Isolated inference bridge for the upstream HR-SegRefiner code.

The upstream network, sampling and patch fusion stay in the pinned source tree.
The bridge supplies inference-only registry and NMS interfaces.
"""
import argparse
from importlib.util import module_from_spec, spec_from_file_location
import json
from pathlib import Path
from runpy import run_path
import sys
from time import monotonic
from types import ModuleType, SimpleNamespace
from unittest.mock import patch

import numpy as np
import torch
from torch import nn
from torchvision.ops import nms


def module(name, **values):
    result = ModuleType(name)
    vars(result).update(values)
    return result


def load_module(name, path):
    spec = spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise ImportError(path)
    result = module_from_spec(spec)
    sys.modules[name] = result
    spec.loader.exec_module(result)
    return result


class BaseModule(nn.Module):
    def __init__(self, init_cfg=None):
        if init_cfg is not None:
            raise ValueError("Unexpected initialization configuration")
        super().__init__()


class Registry:
    @staticmethod
    def register_module():
        return lambda specialization: specialization


def nms_mmcv(proposals, scores, iou_threshold):
    keep = nms(proposals, scores, iou_threshold)
    return torch.cat([proposals[keep], scores[keep,None]], dim=1), keep


class InferenceOnlyLoss(nn.Module):
    def forward(self, *_):
        raise RuntimeError("Training is unavailable in this benchmark adapter")


def load_refiner(source, weights, device, batch_max):
    namespace = "ipr_segrefiner_vendor.models"
    registry = Registry()
    head = None

    def build_network(config):
        params = dict(config)
        if params.pop("type") != "DenoiseUNet" or head is None:
            raise ValueError("Unexpected upstream network")
        return head.DenoiseUNet(**params)

    aliases = {
        "mmcv": module("mmcv", __path__=[]),
        "mmcv.runner": module("mmcv.runner", BaseModule=BaseModule),
        "mmcv.ops": module("mmcv.ops", nms=nms_mmcv),
        "ipr_segrefiner_vendor": module("ipr_segrefiner_vendor", __path__=[]),
        namespace: module(namespace, __path__=[]),
        namespace+".dense_heads": module(namespace+".dense_heads", __path__=[]),
        namespace+".detectors": module(namespace+".detectors", __path__=[]),
        namespace+".builder": module(namespace+".builder", HEADS=registry, DETECTORS=registry,
                                     build_head=build_network, build_loss=lambda _cfg: InferenceOnlyLoss()),
    }
    with patch.dict(sys.modules, aliases):
        models = source/"mmdet/models"
        head = load_module(namespace+".dense_heads.diffusion_unet_head", models/"dense_heads/diffusion_unet_head.py")
        load_module(namespace+".detectors.segrefiner_base", models/"detectors/segrefiner_base.py")
        sem = load_module(namespace+".detectors.segrefiner_semantic", models/"detectors/segrefiner_semantic.py")
        configs = source/"configs/segrefiner"
        initialization = run_path(str(configs/"segrefiner_lr.py"))["model"]
        initialization.pop("type")
        test = run_path(str(configs/"segrefiner_big.py"))
        initialization["task"] = test["task"]
        initialization["test_cfg"] = {**test["model"]["test_cfg"], "batch_max":batch_max}
        model = sem.SegRefinerSemantic(**initialization)
    state = torch.load(weights, map_location="cpu", weights_only=True, mmap=True)
    loss_names = {k for k in state if not k.startswith("denoise_model.")}
    if loss_names != {"loss_texture.sobel.conv_x.weight","loss_texture.sobel.conv_y.weight"}:
        raise ValueError(f"Unexpected unused weights: {sorted(loss_names)}")
    model.load_state_dict({k:v for k,v in state.items() if k not in loss_names}, strict=True)
    return model.eval().to(device), test["img_norm_cfg"]


def infer(model, norm, rgb, coarse, seed):
    if rgb.shape[:2] != coarse.shape or rgb.ndim != 3 or rgb.shape[2] != 3 or min(coarse.shape) < 256:
        raise ValueError("Expected aligned RGB and mask with both sides at least 256 pixels")
    device = next(model.parameters()).device
    image = torch.as_tensor(np.ascontiguousarray(rgb),dtype=torch.float32,device=device).permute(2,0,1)[None]
    mean = image.new_tensor(norm["mean"])[None,:,None,None]
    deviation = image.new_tensor(norm["std"])[None,:,None,None]
    image = (image - mean) / deviation
    # The authorized source returns the mask and a filename but never writes it here.
    mask = SimpleNamespace(masks=coarse[None])
    with torch.inference_mode(), torch.random.fork_rng(devices=[device]):
        with torch.cuda.device(device):
            torch.cuda.manual_seed(seed)
        [(estimate,_)] = model.simple_test_semantic(
            [{"ori_filename":"im.jpg","ori_shape":rgb.shape}],image,[mask])
    if estimate.shape != coarse.shape or not np.isfinite(estimate).all():
        raise ValueError("Invalid upstream estimate")
    return estimate >= .5


def smoke(args):
    started = monotonic()
    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.cuda.reset_peak_memory_stats()
    device = torch.device("cuda:0")
    model, norm = load_refiner(args.source,args.weights,device,args.batch_max)
    y,x = np.ogrid[:384,:512]
    truth = ((x-241)/125)**2 + ((y-175)/85)**2 <= 1
    coarse = ((x-253)/132)**2 + ((y-172)/89)**2 <= 1
    rgb = np.where(truth[:,:,None],np.array([181,99,51]),np.array([26,67,93])).astype(np.uint8)
    result = infer(model,norm,rgb,coarse,179)
    repeat = infer(model,norm,rgb,coarse,179)
    if not np.array_equal(repeat,result):
        raise RuntimeError("The frozen seed did not reproduce the smoke mask")
    value = {"shape":list(result.shape),"mask_pixels":int(result.sum()),"checkpoint_loaded_strict":True,
             "seed":179,"deterministic_smoke":True,"batch_max":args.batch_max,
             "initial_errors":int((coarse^truth).sum()),"remaining_errors":int((result^truth).sum()),
             "peak_cuda_bytes":torch.cuda.max_memory_allocated(),"seconds":monotonic()-started}
    with args.out.open("x",encoding="utf-8") as output:
        json.dump(value,output,indent=2)
    print(json.dumps(value,indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("weights",type=Path)
    parser.add_argument("out",type=Path)
    parser.add_argument("--batch-max",type=int,default=2)
    smoke(parser.parse_args())
