"""Write the parity cases of the gesture prompt (gesturePromptReference, B5 guided cutout).

The reference is the bench of Codex on patch_detection: prompts, anchors,
bounding_crop (tests/study_guided_sam_mask.py), prompt_variants
(tests/study_guided_sam_multi_proposal.py) and the post-processing of
SAM2ImagePredictor (torch bilinear upsampling of the raw logits, Pillow crop and
bilinear resize, threshold at zero). Its modules are imported read-only from
the folder given by --bench; their SHA-256 are written in case.txt so that a
change of the bench is visible.

Usage: python make_gesture_prompt_reference.py OUTPUT_DIR --bench PATH/TO/patch_detection/tests
Files, per case K: image-K.bin (H x W x 3 uint8), guide-K.bin (H x W uint8, 0 or 1),
view-K.bin (1024 x 1024 x 3 uint8), input-K-M.bin (256 x 256 float32 mask input of kind M),
logits-K.bin (256 x 256 float32, raw), expected-K.bin (H x W uint8, 255 inside);
case.txt describes sizes, areas, placements and anchors.
"""
from __future__ import annotations

import argparse
import hashlib
import sys
from pathlib import Path

import numpy as np
import torch
from PIL import Image, ImageDraw

BENCH_FILES = ("study_guided_sam_mask.py", "study_guided_sam_multi_proposal.py", "study_guided_cutout_cnn.py")


def picture(width, height, seed):
    """Structured content (gradients, discs, noise) so that the resampling matters."""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:height, 0:width].astype(np.float64)
    base = np.stack(((x / width) * 200, (y / height) * 180, ((x + y) / (width + height)) * 160), axis=-1)
    base += 40 * np.sin(x / 17.0)[..., None] * np.cos(y / 23.0)[..., None]
    base += rng.normal(0, 12, base.shape)
    image = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8))
    draw = ImageDraw.Draw(image)
    for _ in range(6):
        cx, cy, r = rng.integers(0, width), rng.integers(0, height), rng.integers(10, max(12, min(width, height) // 4))
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=tuple(int(v) for v in rng.integers(0, 256, 3)))
    return np.asarray(image)


def gesture(width, height, shape):
    mask = Image.new("L", (width, height), 0)
    draw = ImageDraw.Draw(mask)
    if shape == "ellipse":
        draw.ellipse((width * .30, height * .25, width * .62, height * .70), fill=1)
    elif shape == "polygon":
        draw.polygon([(width * .15, height * .2), (width * .55, height * .1), (width * .8, height * .6),
                      (width * .45, height * .9), (width * .2, height * .65)], fill=1)
    elif shape == "stroke":
        draw.line([(width * .1, height * .5), (width * .5, height * .45), (width * .85, height * .7)],
                  fill=1, width=max(3, width // 40))
    elif shape == "corner":
        draw.rectangle((0, 0, width * .35, height * .4), fill=1)
    return np.asarray(mask).astype(bool)


CASES = [  # width, height, gesture, area
    (1200, 800, "ellipse", "crop"),
    (1200, 800, "polygon", "whole"),
    (640, 1100, "stroke", "crop"),
    (300, 180, "corner", "whole"),
    (2048, 1536, "polygon", "crop"),
    (901, 677, "ellipse", "whole"),
]


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--bench", type=Path, required=True)
    args = parser.parse_args(argv)
    sys.path.insert(0, str(args.bench))
    from study_guided_sam_mask import bounding_crop, prompts  # noqa: E402
    from study_guided_sam_multi_proposal import prompt_variants  # noqa: E402

    args.output.mkdir(parents=True, exist_ok=False)
    lines = [str(len(CASES))]
    for name in BENCH_FILES:
        lines.append(f"# {name} {hashlib.sha256((args.bench / name).read_bytes()).hexdigest()}")
    lines.append(f"# numpy {np.__version__} pillow {Image.__version__} torch {torch.__version__}")
    rng = np.random.default_rng(2026_11_27)
    for k, (width, height, shape, mode) in enumerate(CASES):
        rgb = picture(width, height, 100 + k)
        guide = gesture(width, height, shape)
        if mode == "crop":
            rows, columns = bounding_crop(guide)
            top, bottom, left, right = rows.start, rows.stop, columns.start, columns.stop
        else:
            top, bottom, left, right = 0, height, 0, width
        area_rgb, area_guide = rgb[top:bottom, left:right], guide[top:bottom, left:right]
        view, coarse, box = prompts(area_rgb, area_guide)
        variants = {name: (mask, points, labels, multi) for name, mask, points, labels, multi in prompt_variants(coarse, box)}
        rgb.tofile(args.output / f"image-{k}.bin")
        guide.astype(np.uint8).tofile(args.output / f"guide-{k}.bin")
        np.ascontiguousarray(view, dtype=np.uint8).tofile(args.output / f"view-{k}.bin")
        lines.append(f"{width} {height} {left} {top} {right} {bottom} {box[0]} {box[1]} {box[2]} {box[3]}")
        for kind, variant in (("mask", "official"), ("weak", "weak_mask")):
            mask, points, labels, multi = variants[variant]
            np.asarray(mask[0], np.float32).tofile(args.output / f"input-{k}-{kind}.bin")
            lines.append(f"{kind} {len(labels)} {int(multi)}")
            lines += [f"{float(px)!r} {float(py)!r} {int(label)}" for (px, py), label in zip(points, labels)]
        # Raw logits with values beyond the clamp, then SAM2ImagePredictor and the bench post-processing.
        yy, xx = np.mgrid[0:256, 0:256]
        logits = (45 * np.sin(xx / 21.0 + k) * np.cos(yy / 27.0) + rng.normal(0, 6, (256, 256))).astype(np.float32)
        logits.tofile(args.output / f"logits-{k}.bin")
        up = torch.nn.functional.interpolate(torch.from_numpy(logits)[None, None], (1024, 1024),
                                             mode="bilinear", align_corners=False)[0, 0].numpy()
        local = np.asarray(Image.fromarray(up).crop(box).resize((right - left, bottom - top),
                                                                 Image.Resampling.BILINEAR)) > 0
        expected = guide.copy()
        expected[top:bottom, left:right] = local
        (expected.astype(np.uint8) * 255).tofile(args.output / f"expected-{k}.bin")
    (args.output / "case.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(CASES)} cases written to {args.output}")


if __name__ == "__main__":
    main()
