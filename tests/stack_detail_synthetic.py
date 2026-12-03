"""Generate a small, reproducible scene for the stack detail audit."""

import argparse
import json
import math
from pathlib import Path

import numpy as np

from bayer_drizzle import bayer_drizzle


HEIGHT, WIDTH = 96, 144
SEED = 7631


def scene(x, y, sigma):
    distance = (x - 30 + .21 * (y - 38)) / math.hypot(1, .21)
    edge = .48 + .34 * np.vectorize(math.erf)(distance / (math.sqrt(2) * sigma))
    radius_square = ((x - 85.25) / sigma)**2 + ((y - 38.25) / (1.45 * sigma))**2
    star = .03 + .78 * np.exp(-.5 * radius_square)
    return np.where(x < 60, edge, np.where(x < 105, star, .35))


def generate(directory):
    directory.mkdir(parents=True, exist_ok=True)
    y, x = np.indices((HEIGHT, WIDTH)) + .5
    rng = np.random.default_rng(SEED)
    best = scene(x, y, .9) + rng.normal(0, .003, x.shape)
    current = scene(x, y, 1.15) + rng.normal(0, .00075, x.shape)
    frames, transforms = [], []
    for dy in (-.25, .25, .75, 1.25):
        for dx in (-.25, .25, .75, 1.25):
            frames.append(scene(x + dx, y + dy, .9) + rng.normal(0, .00075, x.shape))
            transforms.append([[1, 0, dx], [0, 1, dy], [0, 0, 1]])
    candidate, weights = bayer_drizzle(frames, transforms, 'RGGB', (HEIGHT, WIDTH),
                                       scale=2, pixfrac=.5)
    for filename, image in (('best.npy', best), ('current.npy', current),
                            ('drizzle.npy', candidate), ('weights.npy', weights)):
        with (directory / filename).open('xb') as stream:
            np.save(stream, image, allow_pickle=False)
    spec = dict(source_revision='stack_detail_synthetic.py:v1', acquisition=dict(
        kind='synthetic', seed=SEED, best_sigma_px=.9, current_sigma_px=1.15,
        cfa_sigma_px=.9, best_noise_std=.003, current_and_cfa_noise_std=.00075,
        cfa_pattern='RGGB', pixfrac=.5, transforms=transforms,
        current_stack='analytical blurred control, independent of production StackMerge'),
        best_single=dict(linear_npy='best.npy', scale=1),
        current_stack=dict(linear_npy='current.npy', scale=1),
        candidate=dict(linear_npy='drizzle.npy', weight_npy='weights.npy', scale=2),
        regions=dict(edges=[dict(rect=[10, 14, 40, 48], line=[30, 38, 1, .21])],
                     stars=[dict(rect=[73, 26, 24, 24], saturation=1.0)],
                     flats=[dict(rect=[112, 12, 24, 24])]))
    with (directory / 'manifest.json').open('x', encoding='utf-8') as stream:
        json.dump(spec, stream, indent=2)
        stream.write('\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    generate(parser.parse_args().directory)
