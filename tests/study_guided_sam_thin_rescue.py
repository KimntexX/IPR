"""Restore only narrow near-contour additions proposed by CascadePSP."""
import argparse
from pathlib import Path

import numpy as np
import torch

from study_guided_cascadepsp import refine, upstream
from study_guided_cutout_cnn import dilate
from study_guided_sam_mask import bounding_crop
from study_guided_sam_weak_native import run


def rescue(seed, incoming, guide):
    additions = incoming & ~seed
    core = ~dilate(~additions, 5)
    narrow = additions & ~dilate(core, 5)
    local = narrow & dilate(seed, 32)
    return seed | local, seed | (local & dilate(guide, 48))


def create_rescue(plan, guard):
    device = torch.device("cuda")
    module, global_pass, full_pass = upstream(Path(plan["cascade_package"]))
    state = torch.load(plan["cascade_weights"], map_location="cpu", weights_only=True)
    net = module()
    net.load_state_dict({key.removeprefix("module."):value for key,value in state.items()},strict=True)
    del state
    net.eval().to(device)
    net.register_forward_pre_hook(lambda _module,_args: guard())

    def refine_details(rgb, guide, previous):
        seed = previous["native_guarded"]
        bounds = bounding_crop(guide)
        local = seed[bounds]
        passes = dict(refine(rgb[bounds], guide[bounds], net, global_pass, full_pass,
                             device, plan["cascade_side"]))
        thin, guarded = rescue(local, passes["global_local"], guide[bounds])
        results = {}
        for name, proposal in (("native_plus_narrow",thin),("native_plus_narrow_guarded",guarded)):
            full = seed.copy()
            full[bounds] = proposal
            results[name] = full
        return results

    return refine_details


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan,args.result,create_extra=create_rescue)
