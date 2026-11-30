"""One-shot pixel concordance against recorded Git preprocessing, no legacy path kept."""
import argparse
import datetime
import json
from pathlib import Path
import subprocess
import collections
import torch
from click_segmentation import sha256,write_json
from conv_segmentation_data import load_compact_example,materialize_example,photo_balanced_indices
from prompted_conv_segmenter import MODEL_ID,segmentation_loss


def run(manifest,output):
    manifest,output=Path(manifest),Path(output)
    if output.exists():raise FileExistsError(output)
    rows=json.loads(manifest.read_text(encoding='utf-8'))['objects']
    if any(r['split']=='test' for r in rows):raise ValueError('No final test permitted')
    # Historical source is read only for this migration measurement. It is not a
    # selectable implementation in the training engine or the installed tools.
    source=subprocess.run(['git','show','7f17804:tests/conv_segmentation_data.py'],
                          check=True,capture_output=True,encoding='utf-8').stdout
    reference={'__name__':'historical_pixel_reference'};exec(compile(source,'git:7f17804:conv_segmentation_data.py','exec'),reference)
    torch.set_num_threads(2);current_cache={};old_cache={};records=[];compact_bytes=0
    for row in rows:
        compact=load_compact_example(row,512,current_cache)
        current=materialize_example(compact)
        old=reference['load_example'](row,512,old_cache)
        equal=[torch.equal(a,b) for a,b in zip(current,old)]
        loss=segmentation_loss(torch.zeros_like(current[1],dtype=torch.float32),current[1],current[2])
        records.append({'object_id':row['object_id'],'rgb_equal':equal[0],'target_equal':equal[1],
                        'guides_equal':equal[2],'new_loss_finite':bool(torch.isfinite(loss))})
        compact_bytes+=compact['rgb'].nbytes+compact['mask'].nbytes
    train=[r for r in rows if r['split']=='train'];coverage=[]
    for seed in [1729,2718]:
        sampler=photo_balanced_indices(train,seed)
        counts=collections.Counter(next(sampler) for _ in range(1024))
        coverage.append({'seed':seed,'objects_seen':len(counts),'expected':len(train),
                         'draws':{train[i]['object_id']:counts[i] for i in range(len(train))}})
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'model_id':MODEL_ID,'manifest_sha256':sha256(manifest),'tool_sha256':sha256(__file__),
        'historical_preprocessing_git':'7f17804:tests/conv_segmentation_data.py',
        'records':records,'compact_rgb_mask_bytes':compact_bytes,'coverage':coverage,
        'passed':all(all(r[k] for k in ['rgb_equal','target_equal','guides_equal','new_loss_finite']) for r in records)
                 and all(c['objects_seen']==c['expected'] for c in coverage),
        'training_started':False,'user_masks_modified':False,'final_test_opened':False,
        'limits':['One-time historical concordance measurement; no legacy implementation is retained or selectable',
                  'Does not qualify segmentation quality or independence of photographs']}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('manifest',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();r=run(a.manifest,a.output);print('Input concordance passed:',r['passed'])
    raise SystemExit(0 if r['passed'] else 1)
