"""Write a reference case for the C++ click segmentation (objectSegmenterModelCase).

The PyTorch SAM2ImagePredictor is the reference: encoder input, the four candidates
of each click set, the chosen candidate and the full-size mask.
Usage: python make_segmentation_reference.py CHECKPOINT IMAGE OUTPUT_DIR [--width 800]
Files: image.bin (H x W x 3 float32), input.bin (3 x 1024 x 1024), case.txt,
logits-K.bin (4 x 256 x 256), mask-K.bin (H x W uint8, 255 inside).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
import torch
from PIL import Image, ImageOps

sys.path.insert(0, str(Path(__file__).resolve().parent))
from export_sam21_onnx import Decoder, RESOLUTION, choose, load  # noqa: E402

CLICKS = [  # normalized, label 1 keeps, 0 excludes
    [(.50, .45, 1)],
    [(.30, .60, 1)],
    [(.50, .45, 1), (.20, .20, 0)],
    [(.45, .40, 1), (.55, .55, 1), (.80, .85, 0)],
]


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument('checkpoint', type=Path)
    parser.add_argument('image', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--width', type=int, default=800)
    args = parser.parse_args(argv)
    from sam2.sam2_image_predictor import SAM2ImagePredictor
    model = load(args.checkpoint)
    predictor = SAM2ImagePredictor(model)
    picture = ImageOps.exif_transpose(Image.open(args.image)).convert('RGB')
    picture = picture.resize((args.width, round(picture.height*args.width/picture.width)), Image.BICUBIC)
    rgb = np.asarray(picture)
    h, w = rgb.shape[:2]
    args.output.mkdir(parents=True, exist_ok=True)
    (rgb.astype(np.float32)/255).tofile(args.output/'image.bin')
    with torch.no_grad():
        predictor.set_image(rgb)
        predictor._transforms(rgb).numpy().astype(np.float32).tofile(args.output/'input.bin')
        features = predictor._features
        lines = [f'{w} {h} {len(CLICKS)}']
        for k, clicks in enumerate(CLICKS):
            points = np.array([[x*w, y*h] for x, y, _ in clicks])
            labels = np.array([label for _, _, label in clicks])
            masks, iou, _ = Decoder(model).eval()(features['image_embed'], *features['high_res_feats'],
                                           torch.tensor(points/np.array([w, h])*RESOLUTION, dtype=torch.float32)[None],
                                           torch.tensor(labels, dtype=torch.float32)[None],
                                           torch.zeros(1, 1, 256, 256), torch.zeros(1))
            masks, iou = masks[0].numpy(), iou[0].numpy()
            chosen = choose(masks, iou, len(clicks))
            full, scores, _ = predictor.predict(points, labels, multimask_output=len(clicks) == 1)
            full = full[int(np.argmax(scores))] if len(clicks) == 1 else full[0]
            np.clip(masks, -32, 32).astype(np.float32).tofile(args.output/f'logits-{k}.bin')
            ((np.asarray(full) > 0).astype(np.uint8)*255).tofile(args.output/f'mask-{k}.bin')
            lines.append(' '.join([str(len(clicks))] + [f'{x} {y} {label}' for x, y, label in clicks]
                                  + [str(chosen)] + [f'{v:.6f}' for v in iou]))
    (args.output/'case.txt').write_text('\n'.join(lines)+'\n', encoding='ascii')
    print('\n'.join(lines))
    return 0


if __name__ == '__main__':
    sys.exit(main())
