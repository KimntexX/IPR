"""Bounded RGB/mask preparation for the exploratory convolutional B5 pilot."""
import random
import numpy as np
import torch
from PIL import Image
from click_segmentation import read_rgb, sha256, validate_reference
from prompted_conv_segmenter import prompt_maps


def _compact_letterbox(rgb, mask, points, labels, side):
    """Same oriented source grid, aspect retained; padding is unknown, not background."""
    if (not isinstance(side, int) or not 32 <= side <= 1024 or rgb.ndim != 3
            or rgb.shape[2] != 3 or rgb.dtype != np.uint8 or mask.ndim != 2
            or not mask.size or min(rgb.shape[:2]) < 1):
        raise ValueError('Invalid source or side')
    validate_reference(mask, points, labels)
    # read_rgb already scales the RGB proxy to max_side; truth stays native here.
    h, w = rgb.shape[:2]
    if max(h, w) > side:
        raise ValueError('RGB proxy exceeds the requested side')
    mh, mw = mask.shape
    if abs(w/h - mw/mh) > 2/min(h, w):
        raise ValueError('RGB and native mask aspect ratios disagree')
    left, top = (side-w)//2, (side-h)//2
    image = np.zeros((side, side, 3), np.uint8)
    image[top:top+h, left:left+w] = rgb
    target = np.full((side, side), 128, np.uint8)
    with Image.fromarray(mask) as native:
        small = np.array(native.resize((w, h), Image.Resampling.NEAREST))
    if not (small == 255).any():
        raise ValueError('Object disappeared at this resolution; needs local refinement')
    mapped = [[(float(x)*w+left)/side, (float(y)*h+top)/side] for x, y in points]
    target[top:top+h, left:left+w] = small
    # A subpixel click may move onto a different native label after resizing.
    # Refuse that example; never silently move a validation click using the truth.
    validate_reference(target, mapped, labels)
    return {'rgb': image, 'mask': target, 'points': mapped, 'labels': list(labels)}


def materialize_example(prepared):
    """Expand one compact example only; do not retain all RGB/guide floats in RAM."""
    image, target = prepared['rgb'], prepared['mask']
    return (torch.from_numpy(image.copy()).permute(2, 0, 1).unsqueeze(0).float()/255,
            torch.from_numpy(target).unsqueeze(0).unsqueeze(0),
            prompt_maps(prepared['points'], prepared['labels'], *target.shape))


def letterbox(rgb, mask, points, labels, side):
    return materialize_example(_compact_letterbox(rgb, mask, points, labels, side))


def load_compact_example(row, side, rgb_cache):
    key = row['source_sha256']
    if key not in rgb_cache or rgb_cache[key][1]['requested_side'] != side:
        if sha256(row['image']) != key:
            raise ValueError('Source fingerprint changed')
        rgb, metadata = read_rgb(row['image'], side)
        metadata['requested_side'] = side
        rgb_cache[key] = (rgb, metadata)
    rgb, metadata = rgb_cache[key]
    if sha256(row['truth']) != row['truth_sha256']:
        raise ValueError('Reviewed mask fingerprint changed')
    with Image.open(row['truth']) as image:
        if list(image.size) != metadata['oriented_source_size']:
            raise ValueError('Native mask and oriented source dimensions differ')
        mask = np.array(image)
    return _compact_letterbox(rgb, mask, row['points'], row['labels'], side)


def load_example(row, side, rgb_cache):
    return materialize_example(load_compact_example(row, side, rgb_cache))


def photo_balanced_indices(rows, seed):
    """Each capture gets one turn per cycle; its objects cycle without replacement."""
    if not rows or any(r['split'] != 'train' for r in rows):
        raise ValueError('Only a nonempty train partition may be sampled')
    groups = {}
    for i, row in enumerate(rows):
        groups.setdefault(row['capture_id'], []).append(i)
    rng = random.Random(seed)
    remaining = {capture: [] for capture in groups}
    while True:
        captures = sorted(groups)
        rng.shuffle(captures)
        for capture in captures:
            if not remaining[capture]:
                remaining[capture] = list(groups[capture])
                rng.shuffle(remaining[capture])
            yield remaining[capture].pop()
