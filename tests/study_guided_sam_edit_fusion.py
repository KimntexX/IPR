"""Train separate editors for adding subject and removing background."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image
import torch
from torch import nn
from torch.nn import functional as F

from study_guided_occlusion_brackets import metrics
from study_guided_sam_details import reference_features
from study_guided_sam_learned_fusion import PixelFusion, run
from study_guided_sam_mask import quality


class EditFusion(PixelFusion):
    def __init__(self):
        super().__init__()
        self.layers[-1] = nn.Conv2d(16, 2, 1)
        nn.init.zeros_(self.layers[-1].weight)
        nn.init.constant_(self.layers[-1].bias, -2.)

    def forward(self, features):
        return self.layers(features)


def edit_domains(features):
    count = (features[:, 4:] > .5).sum(1, keepdim=True)
    foreground = count > 5
    return foreground, (count > 0) & ~foreground, (count < 10) & foreground


def edit_loss(logits, features, labels):
    _, can_add, can_remove = edit_domains(features)
    domain = torch.cat((can_add, can_remove), 1) & (labels != 128)
    truth = torch.cat((labels == 255, labels == 0), 1)
    positive = domain & truth
    negative = domain & ~truth
    pos = (F.softplus(-logits)*positive).sum((0, 2, 3)) / positive.sum((0, 2, 3)).clamp_min(1)
    neg = (F.softplus(logits)*negative).sum((0, 2, 3)) / negative.sum((0, 2, 3)).clamp_min(1)
    return (pos + 2 * neg).mean() / 3


def edit_masks(base, support, add, remove, threshold):
    updated_positive = (~base) & (support > 0) & (add > threshold)
    updated_negative = base & (support < 1) & (remove > threshold)
    return base | updated_positive, base & ~updated_negative


def assess_edits(guide, truth, model, features, standard):
    before = quality(guide, truth)
    data = torch.from_numpy(features).unsqueeze(0).to("cuda", torch.float32) / 255
    with torch.inference_mode():
        edits = model(data)[0].sigmoid().cpu().numpy()

    def native(values):
        return np.asarray(Image.fromarray(values).resize(guide.shape[::-1], Image.Resampling.BILINEAR))

    add, remove = (native(edit) for edit in edits)
    support = native((features[4:] >= 128).sum(0).astype(np.float32) / 10.)
    base = support > .5
    plus, minus = edit_masks(base, support, add, remove, .50)
    strict_plus, strict_minus = edit_masks(base, support, add, remove, .75)
    scores = {"official": standard, "vote_512": base, "add": plus, "remove": minus,
              "both": plus & (minus | ~base), "both_conservative": strict_plus & (strict_minus | ~base)}
    reference = reference_features(truth, guide)
    return before, {k: metrics(mask, truth, before, reference) for k, mask in scores.items()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    run(args.plan, args.result, model_type=EditFusion, loss_function=edit_loss, measure=assess_edits)
