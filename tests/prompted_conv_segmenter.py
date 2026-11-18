"""First B5 convolutional candidate, initialized from scratch; not a trained model.

The image encoder is independent of prompts. Call encode once, then decode with
new positive/negative maps. No weights, downloads, labels or files are implicit.
"""
import torch
from torch import nn
from torch.nn import functional as F


def _block(inputs, outputs):
    # No image-wide normalization: cached features do not depend on prompt maps.
    return nn.Sequential(nn.Conv2d(inputs, outputs, 3, padding=1), nn.ReLU(),
                         nn.Conv2d(outputs, outputs, 3, padding=1), nn.ReLU())


class PromptedConvSegmenter(nn.Module):
    """RGB [0,1] -> cached pyramid; two prompt maps -> binary mask logits.

    One output is a deliberate v001 limitation: it does not resolve semantic
    ambiguity or provide a calibrated confidence. Not a semantic classifier.
    """
    def __init__(self, width=24):
        super().__init__()
        if not isinstance(width, int) or isinstance(width, bool) or not 4 <= width <= 64:
            raise ValueError('Width must be an integer in [4,64]')
        self.width = width
        channels = [width * 2**i for i in range(4)]
        self.encoder = nn.ModuleList([_block(3 if i == 0 else channels[i-1], c)
                                      for i, c in enumerate(channels)])
        self.bottleneck = _block(channels[3] + 2, channels[3])
        self.decoder = nn.ModuleList([_block(channels[i+1] + channels[i] + 2, channels[i])
                                      for i in (2, 1, 0)])
        self.head = nn.Conv2d(width, 1, 1)

    def encode(self, rgb):
        parameter = self.encoder[0][0].weight
        if (not isinstance(rgb, torch.Tensor) or rgb.ndim != 4 or rgb.shape[1] != 3 or rgb.shape[0] < 1
                or min(rgb.shape[-2:]) < 8 or not rgb.is_floating_point()
                or rgb.dtype != parameter.dtype or rgb.device != parameter.device
                or not torch.isfinite(rgb).all() or (rgb < 0).any() or (rgb > 1).any()):
            raise ValueError('Expected finite N,3,H,W RGB in [0,1], H/W >= 8')
        features = []
        x = rgb
        for i, block in enumerate(self.encoder):
            if i:
                x = F.avg_pool2d(x, 2)
            x = block(x)
            features.append(x)
        return tuple(features)

    def decode(self, features, guides):
        if (not isinstance(features, (tuple, list)) or len(features) != 4
                or any(not isinstance(f, torch.Tensor) or f.ndim != 4 for f in features)):
            raise ValueError('Four cached image feature maps required')
        if (not isinstance(guides, torch.Tensor) or guides.ndim != 4 or guides.shape[1] != 2
                or guides.shape[0] != features[0].shape[0]
                or guides.shape[-2:] != features[0].shape[-2:]
                or not guides.is_floating_point() or not torch.isfinite(guides).all()
                or (guides < 0).any() or (guides > 1).any()):
            raise ValueError('Expected finite N,2,H,W prompt maps in [0,1]')
        for i, feature in enumerate(features):
            expected_size = tuple(v // 2**i for v in guides.shape[-2:])
            if (feature.ndim != 4 or feature.shape[:2] != (guides.shape[0], self.width * 2**i)
                    or feature.shape[-2:] != expected_size or feature.dtype != guides.dtype
                    or feature.device != guides.device):
                raise ValueError('Incompatible cached image features')
        # Max pooling preserves an isolated positive/negative prompt at low resolution.
        prompts = [F.adaptive_max_pool2d(guides, f.shape[-2:]) for f in features]
        x = self.bottleneck(torch.cat((features[3], prompts[3]), dim=1))
        for block, i in zip(self.decoder, (2, 1, 0)):
            x = F.interpolate(x, size=features[i].shape[-2:], mode='bilinear', align_corners=False)
            x = block(torch.cat((x, features[i], prompts[i]), dim=1))
        return self.head(x)

    def forward(self, rgb, guides):
        return self.decode(self.encode(rgb), guides)


def prompt_maps(points, labels, height, width, radius=4.0):
    """Two Gaussian maps, ordered positive/negative, from normalized explicit clicks."""
    if (height < 8 or width < 8 or not points or len(points) != len(labels)
            or not 0 < radius <= 64):
        raise ValueError('Invalid prompt dimensions, radius or clicks')
    if any(label not in (0, 1) for label in labels) or 1 not in labels:
        raise ValueError('Positive prompt required; labels must be 0 or 1')
    result = torch.zeros(1, 2, height, width)
    yy, xx = torch.meshgrid(torch.arange(height), torch.arange(width), indexing='ij')
    for point, label in zip(points, labels):
        if len(point) != 2 or any(not 0 <= v < 1 for v in point):
            raise ValueError('Prompt coordinates must be finite normalized x,y in [0,1)')
        x, y = int(point[0] * width), int(point[1] * height)
        gaussian = torch.exp(-((xx-x).float().square() + (yy-y).float().square()) / (2*radius**2))
        channel = 0 if label else 1
        result[0, channel] = torch.maximum(result[0, channel], gaussian)
    return result


def segmentation_loss(logits, mask):
    """Equal BCE/Dice mixture per annotated image; native labels 0/128/255.

    Unknown pixels have no loss or gradient. An all-unknown target is rejected,
    not treated as a successful training batch. No category absence is inferred.
    """
    if (not isinstance(logits, torch.Tensor) or not isinstance(mask, torch.Tensor)
            or logits.ndim != 4 or logits.shape[1] != 1 or mask.shape != logits.shape
            or not logits.is_floating_point() or logits.shape[0] < 1
            or mask.device != logits.device or not torch.isfinite(logits).all()
            or not ((mask == 0) | (mask == 128) | (mask == 255)).all()):
        raise ValueError('Invalid binary segmentation logits or target labels')
    valid = mask != 128
    counts = valid.sum(dim=(1, 2, 3))
    if (counts == 0).any():
        raise ValueError('Every image needs at least one known pixel')
    target = (mask == 255).to(logits.dtype)
    bce = (F.binary_cross_entropy_with_logits(logits, target, reduction='none') * valid).sum((1, 2, 3)) / counts
    prob = logits.sigmoid() * valid
    truth = target * valid
    dice = 1 - (2*(prob*truth).sum((1, 2, 3)) + 1) / (prob.sum((1, 2, 3)) + truth.sum((1, 2, 3)) + 1)
    return (0.5*bce + 0.5*dice).mean()
