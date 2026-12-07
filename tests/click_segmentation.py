"""Offline B5 D2 bench. No downloads, production edits or implicit ground truth."""
from __future__ import annotations

import argparse
from collections import deque
import hashlib
import io
import json
from pathlib import Path
import platform
import statistics
import time

import numpy as np
from PIL import Image, ImageCms, ImageOps


def sha256(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def write_json(path, data):
    with Path(path).open("x", encoding="utf-8") as stream:
        json.dump(data, stream, indent=2, ensure_ascii=False, allow_nan=False)
        stream.write("\n")


def read_rgb(path, max_side=1024):
    """Orient first; normalize a declared ICC profile to encoded sRGB."""
    with Image.open(path) as source:
        if source.width * source.height > 100_000_000:
            raise ValueError("Input exceeds the bench pixel budget")
        oriented = ImageOps.exif_transpose(source)
        original_size = oriented.size
        profile = source.info.get("icc_profile")
        if profile:
            rgb = ImageCms.profileToProfile(oriented.convert("RGB"),
                ImageCms.ImageCmsProfile(io.BytesIO(profile)), ImageCms.createProfile("sRGB"),
                outputMode="RGB")
            color = "ICC converted to sRGB by Pillow/LittleCMS"
        else:
            rgb = oriented.convert("RGB")
            color = "Untagged rendered image assumed sRGB; not a RAW pipeline qualification"
        rgb.thumbnail((max_side, max_side), Image.Resampling.LANCZOS)
        return np.asarray(rgb).copy(), {"oriented_source_size": list(original_size),
            "analysis_size": list(rgb.size), "color": color,
            "input_icc_sha256": hashlib.sha256(profile).hexdigest() if profile else None}


def validate_clicks(points, labels):
    points = np.asarray(points, dtype=np.float64)
    labels = np.asarray(labels)
    if (points.ndim != 2 or points.shape[1] != 2 or labels.ndim != 1 or len(points) != len(labels)
            or not np.isfinite(points).all() or np.any(points < 0) or np.any(points >= 1)
            or not np.isin(labels, [0, 1]).all() or not np.any(labels == 1)):
        raise ValueError("Need normalized [0,1) clicks, binary labels and a positive click")
    return points, labels.astype(np.int32)


def connected(mask, seeds):
    """4-connected components touching positive seeds, with bounded memory."""
    selected = np.zeros_like(mask, dtype=bool)
    height, width = mask.shape
    queue = deque()
    for x, y in seeds:
        if mask[y, x] and not selected[y, x]:
            selected[y, x] = True
            queue.append((x, y))
    while queue:
        x, y = queue.popleft()
        for xx, yy in ((x-1, y), (x+1, y), (x, y-1), (x, y+1)):
            if 0 <= xx < width and 0 <= yy < height and mask[yy, xx] and not selected[yy, xx]:
                selected[yy, xx] = True
                queue.append((xx, yy))
    return selected


def range_mask(rgb, points, labels, mode, luma_width=.08, chroma_width=.12):
    """Click-centred range witness, not a port of IPR's production range mask."""
    points, labels = validate_clicks(points, labels)
    if rgb.ndim != 3 or rgb.shape[2] != 3 or rgb.dtype != np.uint8 or not rgb.size:
        raise ValueError("Need a nonempty uint8 RGB image")
    if mode not in {"luminance", "color", "combined"}:
        raise ValueError("Unknown range witness")
    value = np.asarray(rgb, dtype=np.float32) / 255
    linear = np.where(value <= .04045, value / 12.92, ((value+.055)/1.055)**2.4)
    luma = linear @ np.array([.2126, .7152, .0722], dtype=np.float32)
    chroma = linear - luma[..., None]
    coords = (points * [rgb.shape[1], rgb.shape[0]]).astype(int)
    selected = np.zeros(rgb.shape[:2], dtype=bool)
    rejected = np.zeros_like(selected)
    for (x, y), positive in zip(coords, labels):
        region = np.ones_like(selected)
        if mode != "color":
            region &= np.abs(luma-luma[y, x]) <= luma_width
        if mode != "luminance":
            region &= np.linalg.norm(chroma-chroma[y, x], axis=2) <= chroma_width
        if positive:
            selected |= region
        else:
            rejected |= region
    return connected(selected & ~rejected, coords[labels == 1])


def boundary(mask):
    mask = np.asarray(mask, dtype=bool)
    padded = np.pad(mask, 1)
    inner = (padded[:-2, 1:-1] & padded[2:, 1:-1]
             & padded[1:-1, :-2] & padded[1:-1, 2:])
    return mask & ~inner


def dilated(mask, radius):
    padded = np.pad(mask, radius)
    result = np.zeros_like(mask)
    for y in range(2*radius+1):
        for x in range(2*radius+1):
            result |= padded[y:y+mask.shape[0], x:x+mask.shape[1]]
    return result


def metrics(prediction, truth, valid=None, boundary_radius=2):
    prediction, truth = np.asarray(prediction, bool), np.asarray(truth, bool)
    if prediction.ndim != 2 or prediction.shape != truth.shape:
        raise ValueError("Mask sizes differ")
    valid = np.ones_like(truth) if valid is None else np.asarray(valid, bool)
    if valid.shape != truth.shape or not valid.any():
        raise ValueError("Invalid annotation validity mask")
    union = np.count_nonzero((prediction | truth) & valid)
    intersection = np.count_nonzero(prediction & truth & valid)
    # Ignore boundary neighbourhoods touching uncertain annotation pixels.
    safe = ~dilated(~valid, boundary_radius + 1)
    a, b = boundary(prediction) & safe, boundary(truth) & safe
    na, nb = int(a.sum()), int(b.sum())
    precision = np.count_nonzero(a & dilated(b, boundary_radius))/na if na else 0
    recall = np.count_nonzero(b & dilated(a, boundary_radius))/nb if nb else 0
    f = 2*precision*recall/(precision+recall) if precision+recall else 0
    return {"iou": intersection/union if union else None,
            "boundary_f": f if na or nb else None, "valid_pixels": int(valid.sum()),
            "boundary_radius_px": boundary_radius}


class Sam21:
    def __init__(self, checkpoint, threads):
        if not Path(checkpoint).is_file():
            raise ValueError("A local checkpoint is required; the bench never downloads weights")
        import torch
        from sam2.build_sam import build_sam2
        from sam2.sam2_image_predictor import SAM2ImagePredictor
        import importlib.metadata
        import inspect
        import sam2
        torch.set_num_threads(threads)
        torch.set_num_interop_threads(1)
        self.torch = torch
        self.predictor = SAM2ImagePredictor(build_sam2("configs/sam2.1/sam2.1_hiera_t.yaml",
            str(Path(checkpoint).resolve()), device="cpu", apply_postprocessing=False))
        self.metadata = {"torch": torch.__version__,
            "torchvision": importlib.metadata.version("torchvision"),
            "sam2": importlib.metadata.version("SAM-2"),
            "config": "configs/sam2.1/sam2.1_hiera_t.yaml",
            "config_sha256": sha256(Path(sam2.__file__).parent/"configs/sam2.1/sam2.1_hiera_t.yaml"),
            "predictor_source_sha256": sha256(inspect.getfile(SAM2ImagePredictor)),
            "postprocessing": False, "hole_and_sprinkle_area": 0}

    def prepare(self, rgb):
        with self.torch.inference_mode():
            self.predictor.set_image(rgb)

    def predict(self, rgb, points, labels):
        points, labels = validate_clicks(points, labels)
        with self.torch.inference_mode():
            masks, scores, _ = self.predictor.predict(
                point_coords=points*np.array([rgb.shape[1], rgb.shape[0]]),
                point_labels=labels, multimask_output=True)
        if not np.isfinite(scores).all():
            raise ValueError("Non-finite model confidence")
        index = int(np.argmax(scores))  # Never pick against the ground truth.
        return masks[index].astype(bool), {"candidate_scores": scores.tolist(),
            "chosen_index": index, "policy": "highest predicted IoU, no ground truth access"}


def validate_reference(data, points, labels):
    if data.ndim != 2 or not np.isin(data, [0, 128, 255]).all():
        raise ValueError("Truth labels must be 0,128(unknown),255")
    points, labels = validate_clicks(points, labels)
    for (x, y), label in zip((points * [data.shape[1], data.shape[0]]).astype(int), labels):
        if data[y, x] != (255 if label else 0):
            raise ValueError("Prompt disagrees with reference or touches uncertain annotation")


def run(manifest_path, output, checkpoint=None, preview_dir=None, allow_reserve=False):
    manifest_path, output = Path(manifest_path), Path(output)
    if output.exists():
        raise FileExistsError(output)
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    cases = manifest["cases"]
    if not cases or len(cases) > 200:
        raise ValueError("Need 1..200 cases")
    if not allow_reserve and any(case.get("split") == "reserve" for case in cases):
        raise ValueError("Reserved sessions require explicit --allow-reserve for final evaluation")
    threads, side = manifest.get("threads", 8), manifest.get("max_side", 1024)
    if not 1 <= threads <= 8 or not 32 <= side <= 1024:
        raise ValueError("Bench budget exceeded")
    import psutil
    available = psutil.virtual_memory().available
    if checkpoint and available < 3 * 1024**3:
        raise MemoryError("Need 3 GiB available RAM before starting SAM bench")
    started = time.perf_counter()
    model = Sam21(checkpoint, threads) if checkpoint else None
    load_ms = (time.perf_counter()-started)*1000 if model else None
    rows = []
    for case in cases:
        path = (manifest_path.parent / case["image"]).resolve()
        rgb, provenance = read_rgb(path, side)
        points, labels = validate_clicks(case["points"], case["labels"])
        truth = valid = None
        if case.get("truth"):
            with Image.open(manifest_path.parent / case["truth"]) as source:
                if source.size != tuple(provenance["oriented_source_size"]):
                    raise ValueError("Truth must match the oriented source dimensions")
                original_mask = source.convert("L")
                validate_reference(np.array(original_mask), points, labels)
                data = np.array(original_mask.resize((rgb.shape[1], rgb.shape[0]), Image.Resampling.NEAREST))
                truth, valid = data == 255, data != 128
        prepare_ms = None
        if model:
            start = time.perf_counter(); model.prepare(rgb)
            prepare_ms = (time.perf_counter()-start)*1000
        for mode in ["luminance", "color", "combined"] + (["sam21_tiny"] if model else []):
            start = time.perf_counter()
            if mode == "sam21_tiny":
                timings = []
                reference = None
                for repeat in range(3):
                    tick = time.perf_counter()
                    mask, info = model.predict(rgb, points, labels)
                    timings.append((time.perf_counter()-tick)*1000)
                    if reference is not None and not np.array_equal(reference, mask):
                        raise ValueError("Repeated CPU predictions changed the binary mask")
                    reference = mask.copy()
            else:
                mask, info = range_mask(rgb, points, labels, mode), {}
            elapsed = (time.perf_counter()-start)*1000
            samples = timings if mode == "sam21_tiny" else [elapsed]
            elapsed = statistics.median(samples)
            memory = psutil.Process().memory_info()
            row = {"case_id": case["id"], "mode": mode, "image_name": path.name,
                "image_sha256": sha256(path), **provenance, "session": case.get("session"),
                "camera": case.get("camera"), "split": case.get("split", "unassigned"),
                "difficulty": case.get("difficulty", "unannotated"),
                "diagnostic_target": case.get("diagnostic_target"),
                "points": points.tolist(), "labels": labels.tolist(), "prepare_ms": prepare_ms if mode=="sam21_tiny" else None,
                "predict_ms": elapsed, "predict_samples_ms": samples,
                "foreground_fraction": float(mask.mean()), **info,
                "process_rss_bytes": memory.rss,
                "process_peak_wset_bytes": getattr(memory, "peak_wset", None),
                "metrics": metrics(mask, truth, valid) if truth is not None else None,
                "truth_sha256": sha256(manifest_path.parent/case["truth"]) if truth is not None else None}
            rows.append(row)
            if preview_dir:
                directory = Path(preview_dir); directory.mkdir(parents=True, exist_ok=True)
                # IDs cannot escape the preview directory. Existing assets are never overwritten.
                name = hashlib.sha256(str(case["id"]).encode()).hexdigest()[:16]
                destination = directory / f"{name}-{mode}.png"
                tinted = rgb.copy(); tinted[mask] = (.55*tinted[mask]+.45*np.array([0,220,255])).astype(np.uint8)
                with destination.open("xb") as stream:
                    Image.fromarray(tinted).save(stream, format="PNG")
            print(case["id"], mode, round(elapsed, 1), "ms", flush=True)
    import datetime
    data = {"schema_version": 1, "data_version": manifest.get("data_version", "v001"),
        "campaign": manifest.get("campaign", "click-segmentation"),
        "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "manifest_sha256": sha256(manifest_path), "probe_sha256": sha256(__file__),
        "model_sha256": sha256(checkpoint) if checkpoint else None,
        "reserve_opened": any(case.get("split") == "reserve" for case in cases),
        "model": model.metadata if model else None, "model_load_ms": load_ms,
        "environment": {"python": platform.python_version(), "platform": platform.platform(),
            "numpy": np.__version__, "threads": threads, "model_device": "cpu", "model_precision": "float32",
            "available_memory_at_start_bytes": available},
        "witness": {"luma_half_width": .08, "chroma_radius": .12, "domain": "linear sRGB",
            "topology": "4-connected components touching positive seeds"},
        "limits": ["No quality score without human/synthetic truth", "Three cached model calls per case, one witness call; not an IPR latency qualification",
            "Range witness is a bench reference, not production IPR parity", "SAM default hole/sprinkle correction disabled",
            "Manifest partitions are declarations, not yet a qualified independent corpus"], "records": rows}
    write_json(output, data)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--checkpoint", type=Path)
    parser.add_argument("--preview-dir", type=Path)
    parser.add_argument("--allow-reserve", action="store_true", help="Open held-out sessions only for an agreed final evaluation")
    args = parser.parse_args()
    run(args.manifest, args.output, args.checkpoint, args.preview_dir, args.allow_reserve)


if __name__ == "__main__":
    main()
