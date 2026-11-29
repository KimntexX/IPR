"""Compact residual U-Net for a painted or traced mask."""

import torch
from torch import nn
import torch.nn.functional as F


def block(inputs, outputs):
    return nn.Sequential(nn.Conv2d(inputs, outputs, 3, padding=1), nn.ReLU(),
                         nn.Conv2d(outputs, outputs, 3, padding=1), nn.ReLU())


class GuidedCutout(nn.Module):
    def __init__(self, use_context=False, supervise_boundary=False):
        super().__init__()
        self.encoder = nn.ModuleList([block(5, 16), block(16, 32), block(32, 64), block(64, 128)])
        self.decoder = nn.ModuleList([block(192, 64), block(96, 32), block(48, 16)])
        self.head = nn.Conv2d(16, 1, 1)
        nn.init.zeros_(self.head.weight)
        nn.init.zeros_(self.head.bias)
        self.use_context = use_context
        if use_context:
            self.overview_encoder = nn.Sequential(
                block(4, 12), nn.AvgPool2d(2),
                block(12, 16), nn.AvgPool2d(2), block(16, 16),
                nn.Conv2d(16, 128, 1))
        self.boundary_head = nn.Conv2d(16, 1, 1) if supervise_boundary else None

    def encode_context(self, overview):
        return self.overview_encoder(overview)

    def forward(self, features, overview=None, indices=None, *, return_boundary=False):
        skips = []
        current = features
        for index, layer in enumerate(self.encoder):
            if index:
                current = F.avg_pool2d(current, 2)
            current = layer(current)
            skips.append(current)
        if self.use_context:
            if overview is None or indices is None:
                raise ValueError("Expected an encoded overview and native tile indices")
            lookup = indices.flatten(1)[:, None, :].expand(-1, current.shape[1], -1)
            context = overview.flatten(2).gather(2, lookup).reshape_as(current)
            current = current + context
        for layer, skip in zip(self.decoder, reversed(skips[:-1])):
            current = F.interpolate(current, size=skip.shape[-2:], mode="bilinear", align_corners=False)
            current = layer(torch.cat((current, skip), dim=1))
        mask = 2*(2*features[:, 3:4]-1) + self.head(current)
        if return_boundary and self.boundary_head is not None:
            return mask, self.boundary_head(current)
        return mask


def masked_loss(logits, labels, guide, valid_band, preservation=(1, 1)):
    known = (labels != 128) & valid_band
    target = (labels == 255).to(logits.dtype)
    keep_foreground, keep_background = preservation
    keep_weight = keep_background + (keep_foreground-keep_background)*target
    weights = known * torch.where(target != guide, 3, keep_weight)
    terms = F.binary_cross_entropy_with_logits(logits, target, reduction="none")
    return (weights*terms).sum()/weights.sum().clamp_min(1)


def boundary_loss(logits, labels, valid_band):
    """Predict the reference boundary where the entire 3x3 neighbourhood is known."""
    target = (labels == 255).to(logits.dtype)
    known = F.avg_pool2d((labels != 128).to(logits.dtype), 3, stride=1, padding=1) == 1
    edge = (F.max_pool2d(target, 3, stride=1, padding=1)
            + F.max_pool2d(-target, 3, stride=1, padding=1)) > 0
    active = known & valid_band
    positive = active & edge
    negative = active & ~edge
    terms = F.binary_cross_entropy_with_logits(logits, edge.to(logits.dtype), reduction="none")
    return ((terms*positive).sum()/positive.sum().clamp_min(1)
            + (terms*negative).sum()/negative.sum().clamp_min(1)) / 2
