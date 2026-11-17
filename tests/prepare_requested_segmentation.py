"""Render a bounded user-approved RAW annotation plan to durable sRGB PNGs."""
import argparse
import json
import os
from pathlib import Path
import threading
import time

import numpy as np
from PIL import Image, ImageCms
import psutil

from analysis.render import RenderServer
from click_segmentation import sha256, write_json


def run(plan, executable, output):
    output.mkdir(parents=True, exist_ok=True)
    os.environ['QT_QPA_PLATFORM'] = 'offscreen'
    os.environ['OMP_NUM_THREADS'] = '8'
    os.environ['MKL_NUM_THREADS'] = '8'
    extra = Path('C:/dev/vcpkg/installed/x64-windows/bin')
    if extra.is_dir(): os.environ['PATH'] = str(extra)+os.pathsep+os.environ.get('PATH', '')
    records = []
    with RenderServer(executable, timeout=10) as server:
        for case in json.loads(plan.read_text(encoding='utf-8'))['cases']:
            source = Path(case['raw']);image_path = output/(source.stem+'.png')
            record_path = output/(source.stem+'.json')
            if image_path.exists() or record_path.exists():
                previous = json.loads(record_path.read_text(encoding='utf-8'))
                if sha256(image_path) != previous['png_sha256'] or sha256(source) != previous['raw_sha256']:
                    raise ValueError('Existing source render changed; refusing overwrite')
                records.append(previous);continue
            if psutil.virtual_memory().available < 4*1024**3:
                raise MemoryError('Release 4 GiB before rendering the next image')
            timer = threading.Timer(120, lambda: server.process.kill() if server.process.poll() is None else None)
            timer.start();tick = time.perf_counter()
            try: pixels, metadata = server.render(source, 'neutral', 0)
            finally: timer.cancel();timer.join()
            # Persist the exact rendered geometry at original definition, no JPEG loss.
            rgb = ((pixels.astype(np.uint32)+128)//257).astype(np.uint8)
            profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
            Image.fromarray(rgb).save(image_path, format='PNG', compress_level=3, icc_profile=profile)
            record = {**case, 'raw_sha256': sha256(source), 'png': str(image_path.resolve()),
                'png_sha256': sha256(image_path), 'render_server_sha256': server.sha256,
                'render_metadata': metadata, 'render_ms_including_png': (time.perf_counter()-tick)*1000,
                'image_size': [rgb.shape[1], rgb.shape[0]], 'recipe': 'neutral; source sidecar not applied',
                'purpose': 'AI preannotation source; not human-validated truth'}
            write_json(record_path, record);records.append(record)
            print(source.name, record['image_size'], round(record['render_ms_including_png']), 'ms', flush=True)
            del pixels, rgb
    return records


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan', type=Path);parser.add_argument('executable', type=Path);parser.add_argument('output', type=Path)
    args = parser.parse_args()
    run(args.plan, args.executable, args.output)
