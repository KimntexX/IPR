"""Export SAM 2.1 tiny as an image encoder and a click decoder (ONNX), then check parity.

The encoder runs once per photo; the decoder answers each click. Coordinates given to
the decoder are already in the 1024 x 1024 input frame. The decoder returns the four
low-resolution mask logits (index 0: single-mask token, 1..3: multimask) with their
predicted IoU, so the engine chooses like SAM2ImagePredictor does.

Usage: python export_sam21_onnx.py CHECKPOINT OUTPUT_DIR IMAGE [IMAGE...]
Writes OUTPUT_DIR/sam21-tiny-encoder.onnx, sam21-tiny-decoder.onnx and parity.json.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import platform
import sys
from pathlib import Path

import numpy as np
import torch
from PIL import Image, ImageOps

RESOLUTION = 1024
CONFIG = 'configs/sam2.1/sam2.1_hiera_t.yaml'
OPSET = 17


class Encoder(torch.nn.Module):
    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, image):
        backbone = self.model.forward_image(image)
        _, features, _, sizes = self.model._prepare_backbone_features(backbone)
        if self.model.directly_add_no_mem_embed:
            features[-1] = features[-1] + self.model.no_mem_embed
        maps = [f.permute(1, 2, 0).reshape(1, -1, h, w) for f, (h, w) in zip(features, sizes)]
        return maps[-1], maps[0], maps[1]


class Decoder(torch.nn.Module):
    def __init__(self, model):
        super().__init__()
        self.prompt = model.sam_prompt_encoder
        self.decoder = model.sam_mask_decoder

    def forward(self, image_embed, high_res_0, high_res_1, point_coords, point_labels,
                mask_input, has_mask_input):
        sparse = self.prompt._embed_points(point_coords, point_labels, pad=True)
        no_mask = self.prompt.no_mask_embed.weight.reshape(1, -1, 1, 1)
        dense = has_mask_input.reshape(1, 1, 1, 1)*self.prompt.mask_downscaling(mask_input)
        dense = dense + (1-has_mask_input.reshape(1, 1, 1, 1))*no_mask
        masks, iou, _, object_score = self.decoder.predict_masks(
            image_embeddings=image_embed, image_pe=self.prompt.get_dense_pe(),
            sparse_prompt_embeddings=sparse, dense_prompt_embeddings=dense,
            repeat_image=False, high_res_features=[high_res_0, high_res_1])
        return masks, iou, object_score


def load(checkpoint):
    from sam2.build_sam import build_sam2
    model = build_sam2(CONFIG, str(checkpoint), device='cpu')
    return model.eval()


def sha256(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def export(model, folder):
    encoder_path, decoder_path = folder/'sam21-tiny-encoder.onnx', folder/'sam21-tiny-decoder.onnx'
    image = torch.zeros(1, 3, RESOLUTION, RESOLUTION)
    # Wrappers start in training mode; the exporter restores that mode on the whole model.
    encoder, decoder = Encoder(model).eval(), Decoder(model).eval()
    with torch.no_grad():
        embed, high0, high1 = encoder(image)
        torch.onnx.export(encoder, (image,), encoder_path, opset_version=OPSET, dynamo=False,
                          input_names=['image'], output_names=['image_embed', 'high_res_0', 'high_res_1'])
        inputs = (embed, high0, high1, torch.tensor([[[500., 400.]]]), torch.tensor([[1.]]),
                  torch.zeros(1, 1, 256, 256), torch.zeros(1))
        torch.onnx.export(decoder, inputs, decoder_path, opset_version=OPSET, dynamo=False,
                          input_names=['image_embed', 'high_res_0', 'high_res_1', 'point_coords',
                                       'point_labels', 'mask_input', 'has_mask_input'],
                          output_names=['masks', 'iou', 'object_score'],
                          dynamic_axes={'point_coords': {1: 'points'}, 'point_labels': {1: 'points'}})
    assert not model.training
    return encoder_path, decoder_path


def stability(logits, delta=.05):
    inner = (logits > delta).sum(axis=(-1, -2))
    outer = (logits > -delta).sum(axis=(-1, -2))
    return np.where(outer > 0, inner/np.maximum(outer, 1), 1.)


def choose(masks, iou, points, thresh=.98):
    """Index chosen by SAM2ImagePredictor: multimask for one click, else stability fallback."""
    if points == 1:
        return 1+int(np.argmax(iou[1:]))
    if stability(masks[0:1])[0] >= thresh:
        return 0
    return 1+int(np.argmax(iou[1:]))


def parity(model, encoder_path, decoder_path, images):
    import onnxruntime as ort
    from sam2.sam2_image_predictor import SAM2ImagePredictor
    predictor = SAM2ImagePredictor(model)
    options = ort.SessionOptions()
    options.intra_op_num_threads = 8
    encoder = ort.InferenceSession(str(encoder_path), options, providers=['CPUExecutionProvider'])
    decoder = ort.InferenceSession(str(decoder_path), options, providers=['CPUExecutionProvider'])
    rng = np.random.default_rng(5)
    rows = []
    for path in images:
        picture = np.asarray(ImageOps.exif_transpose(Image.open(path)).convert('RGB'))
        h, w = picture.shape[:2]
        with torch.no_grad():
            predictor.set_image(picture)
            tensor = predictor._transforms(picture)[None]
        embed, high0, high1 = encoder.run(None, {'image': tensor.numpy()})
        reference = predictor._features
        feature_error = max(float(np.abs(a-b.numpy()).max()) for a, b in zip(
            (embed, high0, high1), (reference['image_embed'], *reference['high_res_feats'])))
        for trial in range(6):
            count = 1 + trial % 3
            clicks = np.stack([rng.uniform(.1, .9, count)*w, rng.uniform(.1, .9, count)*h], -1)
            labels = np.array([1]+[int(v) for v in rng.integers(0, 2, count-1)])
            with torch.no_grad():
                masks_ref, iou_ref, low_ref = predictor.predict(clicks, labels, multimask_output=(count == 1),
                                                                return_logits=True)
            coords = (clicks/np.array([w, h])*RESOLUTION)[None].astype(np.float32)
            masks, iou, _ = decoder.run(None, {
                'image_embed': embed, 'high_res_0': high0, 'high_res_1': high1, 'point_coords': coords,
                'point_labels': labels[None].astype(np.float32), 'mask_input': np.zeros((1, 1, 256, 256), np.float32),
                'has_mask_input': np.zeros(1, np.float32)})
            pick = choose(masks[0], iou[0], count)
            ref_pick = int(np.argmax(iou_ref)) if count == 1 else 0
            low = masks[0, pick]
            ref_low = low_ref[ref_pick]
            ours, theirs = low > 0, np.clip(ref_low, -32, 32) > 0
            union = np.logical_or(ours, theirs).sum()
            rows.append(dict(image=Path(path).name, clicks=count, chosen=pick,
                             max_logit_error=float(np.abs(np.clip(low, -32, 32)-np.clip(ref_low, -32, 32)).max()),
                             low_res_iou=float(np.logical_and(ours, theirs).sum()/union) if union else 1.,
                             iou_error=float(abs(iou[0, pick]-iou_ref[ref_pick]))))
        rows[-1]['feature_error'] = feature_error
    return rows


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument('checkpoint', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('images', type=Path, nargs='+')
    args = parser.parse_args(argv)
    args.output.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(8)
    model = load(args.checkpoint)
    encoder_path, decoder_path = export(model, args.output)
    rows = parity(model, encoder_path, decoder_path, args.images)
    import onnx
    import onnxruntime
    report = dict(schema_version=1, tool='tests/detection/export_sam21_onnx.py', config=CONFIG, opset=OPSET,
                  checkpoint=dict(name=args.checkpoint.name, sha256=sha256(args.checkpoint)),
                  encoder=dict(name=encoder_path.name, sha256=sha256(encoder_path), bytes=encoder_path.stat().st_size),
                  decoder=dict(name=decoder_path.name, sha256=sha256(decoder_path), bytes=decoder_path.stat().st_size),
                  versions=dict(python=platform.python_version(), torch=torch.__version__, onnx=onnx.__version__,
                                onnxruntime=onnxruntime.__version__),
                  images=[dict(name=p.name, sha256=sha256(p)) for p in args.images], rows=rows,
                  worst=dict(max_logit_error=max(r['max_logit_error'] for r in rows),
                             min_low_res_iou=min(r['low_res_iou'] for r in rows),
                             max_iou_error=max(r['iou_error'] for r in rows),
                             max_feature_error=max(r.get('feature_error', 0.) for r in rows)))
    (args.output/'parity.json').write_text(json.dumps(report, indent=1), encoding='utf-8')
    print(json.dumps(report['worst']))
    return 0


if __name__ == '__main__':
    sys.exit(main())
