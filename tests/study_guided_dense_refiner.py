"""Repeat the fixed SAM residual training with denser synthetic gestures."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

from click_segmentation import sha256
from study_guided_cutout_cnn import raster
from study_guided_native_sam_refiner import run


def load_guide(row):
    if row["origin"] != "synthetic_dense_warp":
        return raster(row)
    path = row["guide_path"]
    if sha256(path) != row["guide_sha256"]:
        raise ValueError("Training mask fingerprint changed")
    with Image.open(path) as image:
        if image.mode != "L" or image.size != tuple(row["native_size"]):
            raise ValueError("Synthetic mask geometry changed")
        labels = np.array(image)
    if not ((labels==0) | (labels==255)).all():
        raise ValueError("Synthetic guide is not binary")
    return labels==255


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output,load_train_guide=load_guide)
