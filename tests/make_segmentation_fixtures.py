"""Deterministic control images with known masks; not natural quality validation."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

from click_segmentation import sha256, write_json


def create(directory):
    directory = Path(directory)
    directory.mkdir(exist_ok=False)
    y, x = np.mgrid[:384, :512]
    cases = []
    for name in ["separate-disks", "low-contrast-rectangle", "thin-cross"]:
        rgb = np.full((384, 512, 3), [55, 85, 110], dtype=np.uint8)
        if name == "separate-disks":
            truth = (x-150)**2+(y-192)**2 <= 65**2
            other = (x-380)**2+(y-192)**2 <= 50**2
            rgb[other] = [230, 110, 60]
            rgb[truth] = [230, 110, 60]
            point = [150/512, .5]
        elif name == "low-contrast-rectangle":
            rgb[:] = [120, 125, 130]
            truth = (x >= 130) & (x < 330) & (y >= 90) & (y < 290)
            rgb[truth] = [132, 136, 142]
            point = [230/512, 190/384]
        else:
            truth = ((abs(x-256) < 4) & (y > 70) & (y < 310)) | ((abs(y-192) < 4) & (x > 110) & (x < 400))
            rgb[truth] = [220, 200, 70]
            point = [.5, .5]
        with (directory/f"{name}.png").open("xb") as stream:
            Image.fromarray(rgb).save(stream,format="PNG")
        with (directory/f"{name}-truth.png").open("xb") as stream:
            Image.fromarray(truth.astype(np.uint8)*255).save(stream,format="PNG")
        cases.append({"id": name, "image": f"{name}.png", "truth": f"{name}-truth.png",
            "points": [point], "labels": [1], "session": "synthetic-controls-v001",
            "split": "contract-control", "difficulty": name, "camera": "synthetic"})
    write_json(directory/"manifest.json", {"campaign": "b5-click-synthetic-contracts", "data_version": "v001",
        "threads": 8, "max_side": 1024, "generator_sha256": sha256(__file__), "cases": cases})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    create(parser.parse_args().directory)
