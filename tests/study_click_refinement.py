"""B5: frozen visual prompts and mask-choice diagnostics; no weight fitting."""
import argparse
import datetime
import json
from pathlib import Path
import statistics
import time

import numpy as np
from PIL import Image

from click_segmentation import Sam21, metrics, read_rgb, sha256, validate_reference, write_json


def evaluate(masks, scores, truth, valid):
    masks, scores = np.asarray(masks), np.asarray(scores)
    if (masks.ndim != 3 or scores.shape != (len(masks),) or not np.isfinite(scores).all()
            or not np.isfinite(masks).all() or not np.isin(masks, [0, 1]).all()):
        raise ValueError("Invalid model candidates")
    selected = int(np.argmax(scores))
    values = [metrics(mask, truth, valid) for mask in masks]
    oracle = max(range(len(values)), key=lambda i: values[i]['iou'] if values[i]['iou'] is not None else -1)
    return {"selected_index": selected, "scores": scores.tolist(),
        "selected_metrics": values[selected], "candidate_metrics": values,
        "oracle_best_iou_index": oracle, "oracle_best_iou": values[oracle]['iou'],
        "oracle_scope": "Reference-aware diagnostic upper bound among these candidates; not a usable selection policy"}


def run(plan_path, output, checkpoint, previews=None):
    if Path(output).exists():
        raise FileExistsError(output)
    plan = json.loads(Path(plan_path).read_text(encoding='utf-8'))
    manifest_path = Path(plan['reference_manifest'])
    if sha256(manifest_path) != plan['reference_manifest_sha256']:
        raise ValueError('Frozen manifest changed')
    cases = json.loads(manifest_path.read_text(encoding='utf-8'))['cases']
    if any(c['split'] != 'development' for c in cases):
        raise ValueError('Refinement study only accepts development cases')
    import psutil
    if psutil.virtual_memory().available < 3*1024**3:
        raise MemoryError('Need 3 GiB free before model creation')
    model = Sam21(checkpoint, 8)
    rows = []
    for case in cases:
        rgb, provenance = read_rgb(case['image'], 1024)
        with Image.open(case['truth']) as image:
            original = np.array(image.convert('L'))
            truth_data = np.array(image.resize((rgb.shape[1], rgb.shape[0]), Image.Resampling.NEAREST))
        truth, valid = truth_data == 255, truth_data != 128
        extra = plan['visual_extra_clicks'].get(case['id'], [])
        points, labels = list(case['points']), list(case['labels'])
        start = time.perf_counter(); model.prepare(rgb)
        prepare_ms = (time.perf_counter()-start)*1000
        for step in range(len(extra)+1):
            if step:
                points = points+[extra[step-1]['point']]
                labels = labels+[extra[step-1]['label']]
            validate_reference(original, points, labels)
            for policy, multimask in [('predicted-score-multimask', True), ('single-mask', False)]:
                durations=[]; previous=None
                for repeat in range(3):
                    tick=time.perf_counter()
                    with model.torch.inference_mode():
                        masks,scores,_=model.predictor.predict(
                            point_coords=np.asarray(points)*[rgb.shape[1],rgb.shape[0]],
                            point_labels=np.asarray(labels),multimask_output=multimask)
                    durations.append((time.perf_counter()-tick)*1000)
                    if previous is not None and not np.array_equal(previous,masks):
                        raise ValueError('Repeated CPU candidate masks changed')
                    previous=masks.copy()
                values=evaluate(masks,scores,truth,valid)
                masks=masks.astype(bool)
                row={'object_id':case['id'],'image_name':Path(case['image']).name,
                    'target':case['diagnostic_target'],'camera':case['camera'],'session':case['session'],
                    'source_sha256':sha256(case['image']),'truth_sha256':sha256(case['truth']),
                    'policy':policy,'step':step,'click_count':len(points),'points':list(points),'labels':list(labels),
                    'prepare_once_ms':prepare_ms,'predict_samples_ms':durations,'predict_median_ms':statistics.median(durations),
                    **provenance,**values}
                rows.append(row)
                if previews:
                    folder=Path(previews);folder.mkdir(parents=True,exist_ok=True)
                    for index,mask in enumerate(masks):
                        tinted=rgb.copy();tinted[mask]=(.55*tinted[mask]+.45*np.array([0,220,255])).astype(np.uint8)
                        with (folder/f"{case['id']}-{step}-{policy}-{index}.png").open('xb') as stream:
                            Image.fromarray(tinted).save(stream,format='PNG')
                print(case['id'],step,policy,round(values['selected_metrics']['iou'],3),flush=True)
    memory=psutil.Process().memory_info()
    proof={'schema_version':1,'data_version':'v001','campaign':'b5-visual-click-refinement',
        'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'plan_sha256':sha256(plan_path),'manifest_sha256':sha256(manifest_path),
        'probe_sha256':sha256(__file__),'model_sha256':sha256(checkpoint),'model':model.metadata,
        'device':'cpu','threads':8,'precision':'float32','encoder_cache':'One image encoding reused for all its prompt prefixes and policies',
        'previous_mask_input':False,'peak_process_bytes':getattr(memory,'peak_wset',None),
        'limits':['Exploratory development cases, no reserved data or weight tuning',
            'Extra prompts placed visually by agent before this run, then checked against manual truth',
            'Oracle candidate ranking reads truth and is only an upper bound, never a retained algorithm',
            'Seven objects from six sessions on EOS 60D, manual borders not independently reviewed',
            'Single/multimask policies compared on these data; no validation of a new universal policy'],
        'records':rows}
    write_json(output,proof)
    return proof


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plan',type=Path);parser.add_argument('output',type=Path)
    parser.add_argument('--checkpoint',type=Path,required=True);parser.add_argument('--previews',type=Path)
    args=parser.parse_args();run(args.plan,args.output,args.checkpoint,args.previews)
