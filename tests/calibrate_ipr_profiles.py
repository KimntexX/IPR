"""The colour correction of IPR's styles, from raw files and the JPEG their camera made of them.

    python tests/calibrate_ipr_profiles.py --server iprRenderServer.exe --exiftool exiftool.exe OUTPUT.json FOLDER...

Photos taken in the Neutral picture style are paired block by block: the signal of the sensor, as IPR
develops it with the camera's LibRaw matrix and no curve, and the embedded JPEG. A 3x3 correction that
keeps greys, the contrast and the middle grey of IPR's curve are fitted on three quarters of the photos
and judged on the others. The evidence holds no name of photo. Needs numpy, scipy, Pillow and rawpy.
"""
import argparse
import hashlib
import io
import json
import struct
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'scripts'), str(ROOT / 'tests')]
import build_ipr_profiles as styles  # noqa: E402

BLOCK = 48               # pixels of the raw per side
PER_PHOTO = 300          # blocks, at random among the flat ones
LARGEST_ISO = 1600

REC2020 = np.array(styles.REC2020_TO_XYZ)
SRGB = np.array([[.4123908, .3575843, .1804808], [.2126390, .7151687, .0721923], [.0193308, .1191948, .9505322]])
PROPHOTO = np.array([[.7976749, .1351917, .0313534], [.2880402, .7118741, .0000857], [0, 0, .8252100]])
TO_SRGB = np.linalg.inv(SRGB) @ REC2020
TO_PROPHOTO = np.linalg.inv(PROPHOTO) @ np.array(styles.adapted(styles.REC2020_TO_XYZ))
OKLAB_1 = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
OKLAB_2 = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .4072456426, -.4328520850]])


def oklab(linear_srgb):
    return np.cbrt(linear_srgb @ OKLAB_1.T) @ OKLAB_2.T


def curve(x, contrast, middle_grey):
    """styles.tone over an array."""
    grey = middle_grey ** contrast
    k = (1 - styles.DISPLAY_GREY) * grey / (styles.DISPLAY_GREY - grey)
    power = np.clip(x, 0, 1) ** contrast
    return (1 + k) * power / (power + k)


def develop(rgb, correction, contrast, middle_grey):
    """Linear Rec.2020 of the matrix-only development to linear sRGB, as the engine applies a style."""
    wide = np.clip(rgb @ (TO_PROPHOTO @ correction).T, 0, 1)
    low, high = wide.min(1, keepdims=True), wide.max(1, keepdims=True)
    a, b = curve(low, contrast, middle_grey), curve(high, contrast, middle_grey)
    out = a + (wide - low) / np.maximum(high - low, 1e-9) * (b - a)
    return out @ (TO_SRGB @ np.linalg.inv(TO_PROPHOTO)).T


def correction_of(values):
    """Six free values, the diagonal making each row add up to 1."""
    m = np.eye(3)
    m[0, 1], m[0, 2], m[1, 0], m[1, 2], m[2, 0], m[2, 1] = values
    for i in range(3):
        m[i, i] = 1 - (m[i].sum() - m[i, i])
    return m


def linear_profile(camera):
    """The camera's matrix alone: a style without its curve and its correction."""
    data = styles.dcp(camera, styles.CAMERAS[camera]['matrix'], (1, 0, 0, 0, 1, 0, 0, 0, 1), .1, 'IPR linear', styles.Style(1.0))
    count = struct.unpack('<H', data[8:10])[0]
    entries = [data[10 + 12 * i:22 + 12 * i] for i in range(count)]
    kept = [e for e in entries if struct.unpack('<H', e[:2])[0] != 50940]
    # The entry leaves its twelve bytes behind, so that the offsets of the others still hold.
    return data[:8] + struct.pack('<H', len(kept)) + b''.join(kept) + struct.pack('<I', 0) + bytes(12) + data[10 + 12 * count + 4:]


def neutral_photos(exiftool, folders):
    found = []
    for folder in folders:
        text = subprocess.run([str(exiftool), '-r', '-j', '-ext', 'CR3', '-ext', 'CR2', '-Model', '-PictureStyle', '-ISO', '-DateTimeOriginal',
                               '-HighlightTonePriority', str(folder)], capture_output=True, check=False).stdout
        found += json.loads(text.decode('utf-8', 'replace') or '[]')
    cameras = {}
    for r in found:
        if (r.get('Model') in styles.CAMERAS and r.get('PictureStyle') == 'Neutral' and int(r.get('ISO') or 99999) <= LARGEST_ISO
                and r.get('HighlightTonePriority') in ('Off', 'Disable', None)):
            cameras.setdefault(r['Model'], []).append(r)
    return cameras


def spread(items, wanted):
    """One photo per ten minutes, then regularly over the whole period."""
    items = sorted(items, key=lambda r: r.get('DateTimeOriginal', ''))
    kept = [r for previous, r in zip([{}] + items, items) if r.get('DateTimeOriginal', '')[:15] != previous.get('DateTimeOriginal', '')[:15]]
    return kept[::max(1, len(kept) // wanted)][:wanted]


def pairs(server, path, profile, random):
    """Flat, central, unclipped blocks: (raw signal, JPEG), both linear; None when the photo has too few."""
    import rawpy
    from PIL import Image, ImageOps
    with rawpy.imread(str(path)) as raw:
        w, h, flip, thumb = raw.sizes.width, raw.sizes.height, raw.sizes.flip, raw.extract_thumb()
    if flip in (5, 6):
        w, h = h, w
    rgb, _ = server.working_rgb(path, [0, 0, w, h], profile=profile)
    jpeg = ImageOps.exif_transpose(Image.open(io.BytesIO(thumb.data))).convert('RGB')
    if (jpeg.width > jpeg.height) != (w > h) or jpeg.width < 1500:
        return None
    rows, columns = h // BLOCK, w // BLOCK

    def blocks(image):
        return image[:rows * BLOCK, :columns * BLOCK].reshape(rows, BLOCK, columns, BLOCK, 3)

    shown = np.asarray(jpeg.resize((w, h), Image.BILINEAR) if jpeg.size != (w, h) else jpeg, np.float32) / 255
    shown = blocks(np.where(shown <= .04045, shown / 12.92, ((shown + .055) / 1.055) ** 2.4))
    signal = blocks(rgb)
    a, b = signal.mean((1, 3), dtype=np.float64), shown.mean((1, 3), dtype=np.float64)
    y, x = np.mgrid[0:rows, 0:columns]
    usable = ((np.hypot((y + .5) / rows - .5, (x + .5) / columns - .5) < .42) & (shown.max((1, 3)).max(2) < .97) & (signal.max((1, 3)).max(2) < .9)
              & (signal[..., 1].std((1, 3), dtype=np.float64) < .12 * np.maximum(a[..., 1], 1e-4)) & (a[..., 1] > .002))
    places = np.argwhere(usable)
    if len(places) < 40:
        return None
    places = places[random.permutation(len(places))[:PER_PHOTO]]
    return np.hstack([a[places[:, 0], places[:, 1]], b[places[:, 0], places[:, 1]]])


def fit(photos, model=None):
    """The model over these photos, each free in exposure; the exposures alone for a given model."""
    from scipy.optimize import least_squares
    who = np.repeat(np.arange(len(photos)), [len(p) for p in photos])
    data = np.vstack(photos)
    target = oklab(np.clip(data[:, 3:], 0, 1))

    def unpack(v):
        return (model, v) if model else ((correction_of(v[:6]), v[6], np.exp(v[7])), v[8:])

    def residual(v):
        m, exposure = unpack(v)
        error = (oklab(np.maximum(develop(data[:, :3] * np.exp2(exposure)[who][:, None], *m), 0)) - target) * [.5, 1, 1]
        # Weak preferences: no exposure, none on average, no correction.
        return np.concatenate([10 * error.ravel(), .02 * exposure, [.3 * exposure.mean()], np.zeros(6) if model else .03 * v[:6]])

    start = np.zeros(len(photos)) if model else np.r_[np.zeros(6), 1.2, np.log(.09), np.zeros(len(photos))]
    m, exposure = unpack(least_squares(residual, start, loss='soft_l1', f_scale=.3, max_nfev=60).x)
    result = oklab(np.maximum(develop(data[:, :3] * np.exp2(exposure)[who][:, None], *m), 0))
    gap = np.hypot(result[:, 1] - target[:, 1], result[:, 2] - target[:, 2])
    colourful = np.hypot(target[:, 1], target[:, 2]) > .03
    blue = target[:, 2] < -.03
    turn = np.degrees(np.arctan2(result[:, 2], result[:, 1]) - np.arctan2(target[:, 2], target[:, 1]))
    return m, dict(
        chroma_gap_median=round(float(np.median(gap)) * 100, 3), chroma_gap_p95=round(float(np.percentile(gap, 95)) * 100, 3),
        saturation_ratio=round(float(np.median(np.hypot(result[colourful, 1], result[colourful, 2]) / np.hypot(target[colourful, 1], target[colourful, 2]))), 3),
        blue_hue_turn_degrees=round(float(np.median((turn[blue] + 180) % 360 - 180)), 1) if blue.sum() > 20 else None,
        exposure_spread_ev=round(float(exposure.std()), 3))


def main():
    from analysis.render import RenderServer
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('output', type=Path)
    parser.add_argument('folders', type=Path, nargs='+')
    parser.add_argument('--server', type=Path, required=True)
    parser.add_argument('--exiftool', type=Path, required=True)
    parser.add_argument('--photos', type=int, default=70, help='per camera, at most')
    options = parser.parse_args()
    if options.output.exists():
        parser.error('the evidence exists already')
    cameras = {}
    with tempfile.TemporaryDirectory() as folder, RenderServer(options.server, timeout=300) as server:
        for camera, items in neutral_photos(options.exiftool, options.folders).items():
            profile = Path(folder) / f'{camera} IPR linear.dcp'
            profile.write_bytes(linear_profile(camera))
            random, photos = np.random.default_rng(4), []
            for r in spread(items, options.photos):
                try:
                    found = pairs(server, Path(r['SourceFile']), profile, random)
                except Exception as error:  # noqa: BLE001 - a photo that cannot be read is left out, and said
                    print('left out:', str(error)[:120], flush=True)
                    continue
                if found is not None:
                    photos.append(found)
            order = random.permutation(len(photos))
            held, train = [photos[i] for i in order[:len(photos) // 4]], [photos[i] for i in order[len(photos) // 4:]]
            model, fitted = fit(train)
            shipped = styles.CAMERAS[camera]
            cameras[camera] = dict(
                neutral_photos=len(items), used=len(photos), blocks=int(sum(map(len, photos))), held_out=len(held),
                pairs_sha256=hashlib.sha256(np.vstack(photos).tobytes()).hexdigest(),
                fitted=dict(correction=np.round(model[0], 4).tolist(), contrast=round(float(model[1]), 3), middle_grey=round(float(model[2]), 4)),
                on_the_fit=fitted,
                held_out_libraw=fit(held, (np.eye(3), *model[1:]))[1], held_out_fitted=fit(held, model)[1],
                held_out_shipped=fit(held, (np.array(shipped['correction']).reshape(3, 3), *model[1:]))[1],
                shipped=dict(correction=list(shipped['correction']), middle_grey=shipped['middle_grey']))
            print(camera, json.dumps(cameras[camera], indent=1), flush=True)
    options.output.write_text(json.dumps(dict(
        schema_version=1, data_version='v001', campaign='ipr-profile-calibration', created_utc=datetime.now(timezone.utc).isoformat(timespec='seconds'),
        method=' '.join(__doc__.split('\n\n')[2].split()), units='Oklab chroma x100', cameras=cameras), indent=1), encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
