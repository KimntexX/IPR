"""Export a frozen SAM 2.1 adaptation using the ObjectSegmenter exporter."""

import argparse
import importlib.util
import json
from pathlib import Path

import numpy as np
import onnx
import onnxruntime as ort
import torch

MODEL_ID = 'sam21-tiny-ipr-2718-step8192'
BASE_SHA256 = '7402e0d864fa82708a20fbd15bc84245c2f26dff0eb43a4b5b93452deb34be69'
HEADS_SHA256 = 'd91ad4eac592e0724d64bdcac02f0f4670ee35dac68630b8f1ac6f33352feaa3'


def load_exporter(path):
    spec = importlib.util.spec_from_file_location('ipr_object_segmenter_export', path)
    if spec is None or spec.loader is None:
        raise ValueError(f'Cannot load ObjectSegmenter exporter: {path}')
    exporter = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(exporter)
    return exporter


def load_adaptation(exporter, base, heads):
    model = exporter.load(base)
    state = torch.load(heads, map_location='cpu', weights_only=True)
    modules = ('sam_prompt_encoder', 'sam_mask_decoder')
    if set(state['heads']) != set(modules):
        raise ValueError('Checkpoint must contain both adapted SAM heads')
    for name in modules:
        getattr(model, name).load_state_dict(state['heads'][name], strict=True)
    return model.eval()


def parity(exporter, model, encoder_path, decoder_path):
    options = ort.SessionOptions()
    options.intra_op_num_threads = 4
    encoder, decoder = (ort.InferenceSession(str(path), options, providers=['CPUExecutionProvider'])
                        for path in (encoder_path, decoder_path))
    y, x = np.ogrid[:1024, :1024]
    interior = ((x - 510) / 230) ** 2 + ((y - 485) / 290) ** 2 < 1
    rgb = np.where(interior[..., None], [0.62, 0.32, 0.17], [0.28, 0.31, 0.37])
    rgb += (0.03 * np.sin(x / 9) * np.cos(y / 19))[..., None]
    normalized = (rgb - [0.485, 0.456, 0.406]) / [0.229, 0.224, 0.225]
    image = normalized.transpose(2, 0, 1)[None].astype(np.float32)
    guide = np.where(interior[::4, ::4], 4, -4)[None, None].astype(np.float32)
    torch_encoder = exporter.Encoder(model).eval()
    torch_decoder = exporter.Decoder(model).eval()
    features = encoder.run(None, {'image': image})
    with torch.inference_mode():
        expected_features = torch_encoder(torch.from_numpy(image))
    feature_error = max(float(np.abs(a - b.numpy()).max())
                        for a, b in zip(features, expected_features, strict=True))
    rows = []
    inputs = (
        ('click', [[510, 485]], [1], np.zeros_like(guide), 0),
        ('paint', [[510, 485], [610, 500], [150, 485]], [1, 1, 0], guide, 1),
        ('outline', [[510, 485], [820, 625]], [1, 0], np.roll(guide, 9, axis=3), 1),
    )
    for name, coords, labels, logits, enabled in inputs:
        args = (np.array([coords], dtype=np.float32), np.array([labels], dtype=np.float32),
                logits, np.array([enabled], dtype=np.float32))
        feeds = dict(zip(('image_embed', 'high_res_0', 'high_res_1', 'point_coords',
                          'point_labels', 'mask_input', 'has_mask_input'), (*features, *args), strict=True))
        actual = decoder.run(['masks', 'iou', 'object_score'], feeds)
        with torch.inference_mode():
            expected = torch_decoder(*expected_features, *(torch.from_numpy(a) for a in args))
        errors = {}
        for output, got, want in zip(('masks', 'iou', 'object_score'), actual, expected, strict=True):
            if got.shape != tuple(want.shape) or not np.isfinite(got).all():
                raise ValueError(f'Invalid {output} for {name}')
            errors[output] = float(np.abs(got - want.numpy()).max())
        if enabled:
            feeds['has_mask_input'] = np.zeros(1, dtype=np.float32)
            unguided = decoder.run(['masks'], feeds)[0]
            errors['guide_effect'] = float(np.abs(actual[0] - unguided).max())
            if errors['guide_effect'] <= 0.01:
                raise ValueError(f'Dense guide did not affect {name}')
        if max(errors['masks'], errors['iou'], errors['object_score']) > 0.01:
            raise ValueError(f'ONNX parity failed for {name}: {errors}')
        rows.append({'prompt': name, 'has_mask_input': bool(enabled), 'max_abs': errors})
    if not np.isfinite(feature_error) or feature_error > 0.01:
        raise ValueError(f'Encoder parity failed: {feature_error}')
    return {'fixture': 'synthetic ellipse with texture', 'encoder_max_abs': feature_error, 'rows': rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exporter', type=Path, help='ObjectSegmenter export_sam21_onnx.py')
    parser.add_argument('base', type=Path)
    parser.add_argument('heads', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(4)
    exporter = load_exporter(args.exporter)
    for path, expected in ((args.base, BASE_SHA256), (args.heads, HEADS_SHA256)):
        if exporter.sha256(path) != expected:
            raise ValueError(f'Checkpoint does not match {MODEL_ID}: {path}')
    model = load_adaptation(exporter, args.base, args.heads)
    encoder, decoder = exporter.export(model, args.output)
    for path in (encoder, decoder):
        onnx.checker.check_model(str(path), full_check=True)
    results = parity(exporter, model, encoder, decoder)
    files = {key: {'name': path.name, 'bytes': path.stat().st_size, 'sha256': exporter.sha256(path)}
             for key, path in (('exporter', args.exporter), ('base', args.base), ('heads', args.heads),
                               ('encoder', encoder), ('decoder', decoder))}
    report = {'schema_version': 1, 'model_id': MODEL_ID, 'opset': exporter.OPSET,
              'runtime': {'torch': torch.__version__, 'onnx': onnx.__version__, 'ort': ort.__version__,
                          'provider': 'CPUExecutionProvider'}, 'files': files, 'parity': results}
    (args.output / 'adapted-parity.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(results))


if __name__ == '__main__':
    main()
