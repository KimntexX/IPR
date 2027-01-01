"""Audit frozen reviewed exports before exploratory B5 learning; never train or download."""
import argparse
import collections
import datetime
import json
from pathlib import Path

from click_segmentation import sha256,write_json


def audit_partition(objects, min_train_groups=2, min_validation_groups=1):
    if min_train_groups<1 or min_validation_groups<1:raise ValueError('Independent train/validation groups required')
    if not objects:raise ValueError('No reviewed objects')
    ids=set();owners={key:{} for key in ('source_sha256','capture_id','leakage_group')}
    captures=collections.defaultdict(set);groups=collections.defaultdict(set);categories=collections.Counter()
    counts=collections.Counter();cameras=collections.Counter()
    for row in objects:
        required=('object_id','source_sha256','capture_id','leakage_group','split','reviewer','category')
        if any(not row.get(key) for key in required):raise ValueError('Incomplete reviewed reference metadata')
        if row['object_id'] in ids:raise ValueError('Duplicate object id')
        ids.add(row['object_id']);split=row['split']
        if split not in {'train','validation','test'}:raise ValueError('Unknown partition')
        for key,assigned in owners.items():
            value=row[key]
            if value in assigned and assigned[value]!=split:raise ValueError(key+' crosses partitions')
            assigned[value]=split
        captures[split].add(row['capture_id']);groups[split].add(row['leakage_group'])
        counts[split]+=1;categories[row.get('category_parent') or row['category']]+=1;cameras[row.get('camera','unknown')]+=1
    reasons=[]
    if len(groups['train'])<min_train_groups:reasons.append('Need at least '+str(min_train_groups)+' independently assigned training session/camera groups')
    if len(groups['validation'])<min_validation_groups:reasons.append('Need at least '+str(min_validation_groups)+' independent validation session/camera group')
    return {'can_run_exploratory_training':not reasons,'generalization_qualified':False,'blocking_reasons':reasons,
        'minimum_policy':{'train_groups':min_train_groups,'validation_groups':min_validation_groups,
            'meaning':'Engineering guard against same-scene fitting, not a statistical sufficiency criterion'},
        'by_split':{s:{'objects':counts[s],'captures':len(captures[s]),'groups':len(groups[s]),
                      'group_ids':sorted(groups[s])} for s in ('train','validation','test')},
        'category_counts':dict(categories),'camera_object_counts':dict(cameras),
        'final_test_used_for_learning':False,'reserve_pixels_opened':False,
        'limits':['Objects and augmented crops are not independent photos',
            'Declared grouping and near-duplicate audit still need human qualification',
            'Passing the minimum gate does not qualify a production model or a training corpus']}


def run(manifest, expected_sha, output):
    manifest,output=Path(manifest),Path(output)
    if output.exists():raise FileExistsError(output)
    if sha256(manifest)!=expected_sha:raise ValueError('Reviewed export fingerprint changed')
    data=json.loads(manifest.read_text(encoding='utf-8'))
    if data.get('schema_version')!=1 or not data.get('tool_sha256'):raise ValueError('Reviewed corpus export required')
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
            'reviewed_export':str(manifest.resolve()),'reviewed_export_sha256':expected_sha,
            'tool_sha256':sha256(__file__),'training_started':False,**audit_partition(data['objects'])}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('manifest',type=Path)
    p.add_argument('expected_sha256');p.add_argument('output',type=Path);a=p.parse_args()
    result=run(a.manifest,a.expected_sha256,a.output)
    print(json.dumps({'training_ready':result['can_run_exploratory_training'],'groups':result['by_split'],
                      'blocking_reasons':result['blocking_reasons']}))
