"""B5 convolutional candidate with global prompt conditioning, from scratch.

The image encoder is independent of prompts. Call encode once, then decode with
new positive/negative maps. No weights, downloads, labels or files are implicit.
"""
import torch
from torch import nn
from torch.nn import functional as F

MODEL_ID = 'ipr-prompted-conv-v002'


def _coordinates(height, width, reference):
    y, x = torch.meshgrid(torch.linspace(-1, 1, height, device=reference.device, dtype=reference.dtype),
                          torch.linspace(-1, 1, width, device=reference.device, dtype=reference.dtype), indexing='ij')
    return torch.stack((x, y)).unsqueeze(0)


def _block(inputs, outputs):
    # No image-wide normalization: cached features do not depend on prompt maps.
    return nn.Sequential(nn.Conv2d(inputs, outputs, 3, padding=1), nn.ReLU(),
                         nn.Conv2d(outputs, outputs, 3, padding=1), nn.ReLU())


class PromptedConvSegmenter(nn.Module):
    """RGB [0,1] -> cached pyramid; two prompt maps -> binary mask logits.

    One output remains a limitation: it does not resolve semantic
    ambiguity or provide a calibrated confidence. Not a semantic classifier.
    """
    def __init__(self, width=24):
        super().__init__()
        if not isinstance(width, int) or isinstance(width, bool) or not 4 <= width <= 64:
            raise ValueError('Width must be an integer in [4,64]')
        self.width = width
        channels = [width * 2**i for i in range(4)]
        self.encoder = nn.ModuleList([_block(5 if i == 0 else channels[i-1], c)
                                      for i, c in enumerate(channels)])
        self.context = nn.ModuleList([nn.Sequential(
            nn.Conv2d(channels[3], channels[3], 3, padding=d, dilation=d, groups=channels[3]),
            nn.ReLU(), nn.Conv2d(channels[3], channels[3], 1), nn.ReLU()) for d in (1, 2, 4, 8, 16)])
        # Appearance at positive/negative guides, image context, coordinates and presence.
        descriptor_size = 2*sum(channels) + channels[3] + 6
        self.condition = nn.Sequential(nn.Linear(descriptor_size, 128), nn.ReLU(),
                                       nn.Linear(128, 2*sum(channels)))
        self.bottleneck = _block(channels[3] + 4, channels[3])
        self.decoder = nn.ModuleList([_block(channels[i+1] + channels[i] + 4, channels[i])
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
        coordinates = _coordinates(*rgb.shape[-2:], rgb).expand(rgb.shape[0], -1, -1, -1)
        x = torch.cat((rgb, coordinates), dim=1)
        for i, block in enumerate(self.encoder):
            if i:
                x = F.avg_pool2d(x, 2)
            x = block(x)
            if i == 3:
                for context in self.context:
                    x = x + context(x)
            features.append(x)
        return tuple(features)

    def _condition(self, features, guides):
        parts = []
        for feature in features:
            weights = F.adaptive_max_pool2d(guides, feature.shape[-2:])
            mass = weights.sum((-2, -1)).clamp_min(1e-6)
            appearance = torch.einsum('nchw,nphw->npc', feature, weights) / mass.unsqueeze(-1)
            parts.append(appearance.flatten(1))
        coordinates = _coordinates(*guides.shape[-2:], guides).expand(guides.shape[0], -1, -1, -1)
        peaks = (guides == 1).to(guides.dtype)
        counts = peaks.sum((-2, -1))
        location = torch.einsum('nchw,nphw->npc', coordinates, peaks) / counts.clamp_min(1).unsqueeze(-1)
        parts.extend((features[3].mean((-2, -1)), location.flatten(1), (counts > 0).to(guides.dtype)))
        values = self.condition(torch.cat(parts, dim=1))
        sizes = [self.width*2**i for i in range(4)]
        gains, biases = values.chunk(2, dim=1)
        return list(zip(gains.split(sizes, dim=1), biases.split(sizes, dim=1)))

    @staticmethod
    def _modulate(feature, coefficients):
        gain, bias = coefficients
        return feature*(1 + .25*gain.tanh()[:, :, None, None]) + .25*bias.tanh()[:, :, None, None]

    def decode(self, features, guides):
        if (not isinstance(features, (tuple, list)) or len(features) != 4
                or any(not isinstance(f, torch.Tensor) or f.ndim != 4 for f in features)):
            raise ValueError('Four cached image feature maps required')
        if (not isinstance(guides, torch.Tensor) or guides.ndim != 4 or guides.shape[1] != 2
                or guides.shape[0] != features[0].shape[0]
                or guides.shape[-2:] != features[0].shape[-2:]
                or not guides.is_floating_point() or not torch.isfinite(guides).all()
                or (guides < 0).any() or (guides > 1).any()
                or (guides[:, 0].amax((-2, -1)) != 1).any()):
            raise ValueError('Expected finite N,2,H,W prompt maps in [0,1]')
        for i, feature in enumerate(features):
            expected_size = tuple(v // 2**i for v in guides.shape[-2:])
            if (feature.ndim != 4 or feature.shape[:2] != (guides.shape[0], self.width * 2**i)
                    or feature.shape[-2:] != expected_size or feature.dtype != guides.dtype
                    or feature.device != guides.device):
                raise ValueError('Incompatible cached image features')
        # Max pooling preserves an isolated positive/negative prompt at low resolution.
        prompts = [F.adaptive_max_pool2d(guides, f.shape[-2:]) for f in features]
        coordinates = [_coordinates(*f.shape[-2:], f).expand(f.shape[0], -1, -1, -1) for f in features]
        condition = self._condition(features, guides)
        x = self.bottleneck(torch.cat((features[3], prompts[3], coordinates[3]), dim=1))
        x = self._modulate(x, condition[3])
        for block, i in zip(self.decoder, (2, 1, 0)):
            x = F.interpolate(x, size=features[i].shape[-2:], mode='bilinear', align_corners=False)
            x = block(torch.cat((x, features[i], prompts[i], coordinates[i]), dim=1))
            x = self._modulate(x, condition[i])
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


def segmentation_loss(logits, mask, guides):
    """0.4 BCE + 0.4 Dice + 0.2 explicit-click BCE per annotated image.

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
    if (not isinstance(guides, torch.Tensor) or guides.shape != (logits.shape[0], 2, *logits.shape[-2:])
            or guides.dtype != logits.dtype or guides.device != logits.device
            or not torch.isfinite(guides).all() or (guides < 0).any() or (guides > 1).any()):
        raise ValueError('Invalid prompt maps for loss')
    positive, negative = guides[:, :1] == 1, guides[:, 1:] == 1
    if (positive.sum((1, 2, 3)) == 0).any() or (positive & (mask != 255)).any() or (negative & (mask != 0)).any():
        raise ValueError('Click labels must agree with known foreground/background')
    target = (mask == 255).to(logits.dtype)
    bce = (F.binary_cross_entropy_with_logits(logits, target, reduction='none') * valid).sum((1, 2, 3)) / counts
    prob = logits.sigmoid() * valid
    truth = target * valid
    dice = 1 - (2*(prob*truth).sum((1, 2, 3)) + 1) / (prob.sum((1, 2, 3)) + truth.sum((1, 2, 3)) + 1)
    clicked = positive | negative
    click_loss = (F.binary_cross_entropy_with_logits(logits, positive.to(logits.dtype), reduction='none')
                  * clicked).sum((1, 2, 3)) / clicked.sum((1, 2, 3))
    return (0.4*bce + 0.4*dice + 0.2*click_loss).mean()
