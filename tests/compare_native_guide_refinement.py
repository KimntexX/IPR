"""Compare the C++ guide refiner against the frozen Python candidate."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
import subprocess
import tempfile
from time import perf_counter

import numpy as np
from PIL import Image, ImageFilter

from click_segmentation import sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from prepare_guided_cutout import read_json
from study_guided_cutout_classical import measure
from study_guided_cutout_cnn import raster, read_object
from study_guided_cutout_geodesic import corrections


def compare(plan_path, expected_path, probe, result):
    if result.exists():
        raise FileExistsError(result)
    plan = read_json(plan_path)
    expected = read_json(expected_path)
    if expected["plan_sha256"] != sha256(plan_path) or plan["candidate"] != "wide-and-smoothed":
        raise ValueError("Unexpected confirmation candidate or plan")
    gestures = load_cases(plan)
    indices = {(r["object_id"], r["guide"]): r for r in expected["records"]}
    configuration = read_json(Path(plan["comparators"][1]))["selected"]
    rows = []
    with tempfile.TemporaryDirectory() as directory:
        inputs = Path(directory)
        rgb_file, guide_file, out_file = (inputs / name for name in ("rgb8", "guide01", "result01"))
        for gesture in gestures:
            rgb, ref = read_object([gesture])
            guide = raster(gesture)
            height, width = guide.shape
            rgb.tofile(rgb_file)
            guide.astype(np.uint8).tofile(guide_file)
            invoked = subprocess.run(
                [str(probe.resolve()), str(width), str(height), str(rgb_file), str(guide_file), str(out_file)],
                capture_output=True, text=True, check=True, timeout=90)
            native_seconds = float(invoked.stdout.strip())
            native = np.fromfile(out_file, np.uint8).reshape(guide.shape)
            if np.any(native > 1):
                raise ValueError("Invalid binary mask from native probe")
            out_file.unlink()
            started = perf_counter()
            _, wide, band = next(corrections(rgb, guide, [configuration]))
            smooth = np.asarray(Image.fromarray(rgb).filter(ImageFilter.GaussianBlur(1.5)))
            _, blurred, _ = next(corrections(smooth, guide, [configuration]))
            python = np.where(wide == blurred, wide, guide)
            python_seconds = perf_counter() - started
            key = (gesture["object_id"], gesture["guide"])
            control = indices[key]["scores"][plan["candidate"]]
            metrics = measure(python, ref == 255, ref != 128)
            if any(value != control[metric] for metric, value in metrics.items()):
                raise ValueError("Python confirmation did not reproduce")
            differences = int(np.count_nonzero(native != python))
            outside = int(np.count_nonzero((native != guide) & ~band))
            name = Path(gesture["image"]).name
            rows.append({"image": name, "object_id": key[0], "guide": key[1], "width": width, "height": height,
                         "gesture_mask_sha256": gesture["gesture_mask_sha256"], "different_pixels": differences,
                         "edits_outside_band": outside, "python_seconds": python_seconds,
                         "native_seconds": native_seconds})
            print(f"{name} {key[1]}: {differences} different, {native_seconds:.3f}s vs {python_seconds:.3f}s",
                  flush=True)
    write_json(result, {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
                        "inputs": {str(p): sha256(p) for p in (plan_path, expected_path, probe)},
                        "records": rows, "different_pixels": sum(r["different_pixels"] for r in rows),
                        "edits_outside_band": sum(r["edits_outside_band"] for r in rows),
                        "timing_scope": "Mask calculation only, on the same host; excludes input and output file I/O",
                        "native_median_seconds": median(r["native_seconds"] for r in rows),
                        "native_max_seconds": max(r["native_seconds"] for r in rows),
                        "python_median_seconds": median(r["python_seconds"] for r in rows),
                        "python_max_seconds": max(r["python_seconds"] for r in rows)})
    return not any(r["different_pixels"] or r["edits_outside_band"] for r in rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "expected", "probe", "result"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    raise SystemExit(0 if compare(args.plan, args.expected, args.probe, args.result) else 1)
