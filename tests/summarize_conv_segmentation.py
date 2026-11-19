"""Summarize completed pilot seeds/witnesses with object/photo/session weighting."""
import argparse
import datetime
import json
from pathlib import Path
import statistics
from click_segmentation import sha256, write_json


def grouped_iou(records):
    seen=set();photos={};owners={}
    for row in records:
        if row['object_id'] in seen:raise ValueError('Duplicate object in one evaluation state')
        seen.add(row['object_id'])
        value=row['iou_512_letterbox']
        if value is None or not 0<=value<=1:raise ValueError('Defined IoU in [0,1] required')
        photo,group=row['capture_id'],row['leakage_group']
        if photo in owners and owners[photo]!=group:raise ValueError('Capture assigned to two session groups')
        owners[photo]=group;photos.setdefault(photo,[]).append(value)
    if not photos:raise ValueError('Empty evaluation')
    groups={}
    for photo,values in photos.items():groups.setdefault(owners[photo],[]).append(statistics.mean(values))
    return {'objects':len(records),'captures':len(photos),'groups':len(groups),
            'mean_object_iou':statistics.mean(r['iou_512_letterbox'] for r in records),
            'mean_capture_iou':statistics.mean(statistics.mean(v) for v in photos.values()),
            'mean_group_iou':statistics.mean(statistics.mean(v) for v in groups.values()),
            'per_capture':{k:statistics.mean(v) for k,v in photos.items()},
            'per_group':{k:statistics.mean(v) for k,v in groups.items()}}


def summarize(runs_path, baseline_path, output):
    output=Path(output)
    if output.exists():raise FileExistsError(output)
    runs=json.loads(Path(runs_path).read_text(encoding='utf-8'))
    records=[];identities=[];manifest_hash=None;object_ids=None;model_id=None
    for entry in runs:
        path=Path(entry['result']);data=json.loads(path.read_text(encoding='utf-8'))
        if data['completion']!='complete' or data['completed_steps']!=1024:
            raise ValueError('Both completed 1024-step seeds required')
        if data.get('final_test_opened'):raise ValueError('Unexpected final-test exposure')
        if not data.get('model_id'):raise ValueError('Result must identify its model architecture')
        if model_id and data['model_id']!=model_id:raise ValueError('Mixed model architectures')
        model_id=data['model_id']
        if manifest_hash and manifest_hash!=data['manifest_sha256']:raise ValueError('Mismatched data manifests')
        manifest_hash=data['manifest_sha256']
        ids={r['object_id'] for r in data['validation']['last']}
        if object_ids and object_ids!=ids:raise ValueError('Mismatched validation objects')
        object_ids=ids
        records.append({'seed':entry['seed'],'result_sha256':sha256(path),
            'validation':{state:grouped_iou(rows) for state,rows in data['validation'].items() if state!='train_last'},
            'train_last':grouped_iou(data['validation']['train_last']),
            'wall_seconds':data['wall_seconds'],'peak_process_wset_bytes':data['peak_process_wset_bytes']})
        identities.append({'path':str(path),'sha256':sha256(path)})
    baseline=json.loads(Path(baseline_path).read_text(encoding='utf-8'))
    if baseline['manifest_sha256']!=manifest_hash:raise ValueError('Witness used another manifest')
    witnesses={}
    for mode in sorted({r['mode'] for r in baseline['records']}):
        rows=[r for r in baseline['records'] if r['mode']==mode]
        if {r['object_id'] for r in rows}!=object_ids:raise ValueError('Witness objects differ')
        witnesses[mode]=grouped_iou([{**r,'iou_512_letterbox':r['metrics_512_letterbox']['iou']} for r in rows])
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'tool_sha256':sha256(__file__),'manifest_sha256':manifest_hash,'model_id':model_id,'inputs':identities,
        'baseline_sha256':sha256(baseline_path),'seeds':records,'witnesses':witnesses,
        'metric_domain':'512 letterbox, unknown excluded; not native IoU',
        'checkpoint_selection':'Last only fixed in advance; milestones are descriptive',
        'limits':['Two seeds are two runs, not two independent photo corpora',
                  'Only five validation captures/four session groups; no broad generalization or significance claim',
                  'No hyperparameter selection or final-test use']}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('runs',type=Path);p.add_argument('baselines',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();summarize(a.runs,a.baselines,a.output)
