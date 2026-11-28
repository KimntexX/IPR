"""Read-only checks on the current native human-mask export schema."""
from pathlib import Path
import numpy as np
from PIL import Image
from click_segmentation import sha256, validate_reference


def audit_native(row):
    path = Path(row['truth'])
    if sha256(path) != row['truth_sha256']:
        raise ValueError('Mask fingerprint changed')
    with Image.open(path) as image:
        if image.mode != 'L':
            raise ValueError('Expected native single-channel mask')
        size = list(image.size)
        mask = np.array(image)
    if size != row['oriented_size']:
        raise ValueError('Native mask dimensions changed')
    validate_reference(mask, row['points'], row['labels'])
    counts = {name: int((mask == value).sum()) for name, value in
              [('background', 0), ('uncertain', 128), ('foreground', 255)]}
    if counts != row['mask_pixels']:
        raise ValueError('Native mask counts changed')
    if not counts['foreground']:
        raise ValueError('Empty reviewed foreground')
    yy, xx = np.where(mask == 255)
    bbox = [int(xx.min()), int(yy.min()), int(xx.max())+1, int(yy.max())+1]
    if bbox != row['bbox_xyxy_exclusive']:
        raise ValueError('Native foreground bounds changed')
    return {'size': size, 'mask_pixels': counts, 'labels': np.unique(mask).tolist(),
            'bbox_matches': True, 'prompts_consistent': True, 'mask_sha256_matches': True}
