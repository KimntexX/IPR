"""Explicit sampling contracts for the current B5 training experiments."""
import random
from conv_segmentation_data import photo_balanced_indices


def batches(rows, seed, mode, completed_steps=0, photo_offset_steps=0):
    if mode not in ('photo', 'mixed_photo_object') or completed_steps < 0 or photo_offset_steps < 0:
        raise ValueError('Invalid sampling contract')
    photo = photo_balanced_indices(rows, seed)
    if mode == 'photo':
        for _ in range(2*(photo_offset_steps+completed_steps)):
            next(photo)
        while True:
            yield [next(photo), next(photo)]
    else:
        # Independent object cycles: each target appears once per shuffled cycle.
        # A batch always has one photo-balanced and one object-balanced draw.
        # Duplicates across streams are allowed and included in exposure counts.
        rng = random.Random(seed+910001)
        remaining = []
        for step in range(completed_steps+1):
            if not remaining:
                remaining = list(range(len(rows)))
                rng.shuffle(remaining)
            pair = [next(photo), remaining.pop()]
        yield pair
        while True:
            if not remaining:
                remaining = list(range(len(rows)))
                rng.shuffle(remaining)
            yield [next(photo), remaining.pop()]
