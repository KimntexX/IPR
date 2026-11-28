"""Train-only integer geometry, with exactly the same map for RGB/mask/guides."""
import random
import torch


def transform(example, flip, dx, dy):
    rgb, target, guides = example
    height, width = target.shape[-2:]
    if (rgb.shape != (1, 3, height, width) or target.shape != (1, 1, height, width)
            or guides.shape != (1, 2, height, width) or type(flip) is not bool
            or type(dx) is not int or type(dy) is not int
            or abs(dx) >= width or abs(dy) >= height):
        raise ValueError('Invalid integer geometry')
    tensors = [torch.flip(t, [-1]) if flip else t for t in example]
    destination = [torch.zeros_like(rgb), torch.full_like(target, 128), torch.zeros_like(guides)]
    # New positions equal old positions + offset. Padding is unknown, never negative truth.
    sx, sy = max(0, -dx), max(0, -dy)
    tx, ty = max(0, dx), max(0, dy)
    w, h = width-abs(dx), height-abs(dy)
    for source, output in zip(tensors, destination):
        output[..., ty:ty+h, tx:tx+w] = source[..., sy:sy+h, sx:sx+w]
    return tuple(destination)


def augment(example, seed, step, slot):
    """Stateless candidates; reject lost clicks or >20% cropped foreground, then identity."""
    rng = random.Random(f'b5-geometry-v001:{seed}:{step}:{slot}')
    _, original, original_guides = example
    original_pixels = int((original == 255).sum())
    counts = (original_guides == 1).sum(dim=(0, 2, 3))
    if original_pixels == 0 or int(counts[0]) == 0:
        raise ValueError('Training geometry requires foreground and positive click')
    for attempt in range(8):
        flip, dx, dy = bool(rng.randrange(2)), rng.randint(-32, 32), rng.randint(-32, 32)
        result = transform(example, flip, dx, dy)
        _, target, guides = result
        if (not torch.equal((guides == 1).sum(dim=(0, 2, 3)), counts)
                or int((target == 255).sum()) < .8*original_pixels):
            continue
        positive, negative = guides[:, :1] == 1, guides[:, 1:] == 1
        if (positive & (target != 255)).any() or (negative & (target != 0)).any():
            raise ValueError('Geometry broke the click contract')
        return result, {'flip': flip, 'dx': dx, 'dy': dy, 'rejected_candidates': attempt}
    return example, {'flip': False, 'dx': 0, 'dy': 0, 'rejected_candidates': 8, 'identity_fallback': True}
