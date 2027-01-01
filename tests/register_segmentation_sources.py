"""Register frozen annotation renders without changing prior group assignments."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from click_segmentation import sha256, write_json


def identify_captures(cases):
    families={}
    for case in cases:
        taken=case.get('date_hint') or case.get('source_hint',{}).get('taken')
        camera=case.get('camera')
        stem=Path(case.get('raw_source') or case['image']).stem.upper()
        match=re.match(r'^(6V1A\d{4}|7Y6A\d{4}|IMG_\d+)',stem)
        if taken and camera and match:
            key=camera+'|'+taken+'|'+match[0]
            case['capture_id']=hashlib.sha256(key.encode()).hexdigest()[:24]
        else:case['capture_id']=case['id']
        families.setdefault(case['capture_id'],[]).append(case)
    for entries in families.values():
        if len({c['split'] for c in entries})!=1:
            raise ValueError('Capture family crosses datasets; refusing to move the reserve')
        preferred=next((c for c in entries if c.get('raw_source')),entries[0])
        for case in entries:
            if case is not preferred:case['alternative_render_of']=preferred['id']
    return families


def register(previous,renders,inventory,output):
    data=json.loads(previous.read_text(encoding='utf-8'))
    queue=json.loads(inventory.read_text(encoding='utf-8'))
    metadata={Path(r['file']).stem:r for r in queue['records']}
    known={c['id'] for c in data['cases']}
    groups=data.setdefault('groups',{c['leakage_group']:c['split'] for c in data['cases']})
    for path in sorted(renders.glob('6V1A*.json')):
        render=json.loads(path.read_text(encoding='utf-8'));raw=Path(render['raw'])
        info=metadata[raw.stem]
        if sha256(render['png'])!=render['png_sha256']:raise ValueError('Rendered PNG changed')
        key='requested-'+raw.stem+'-'+render['png_sha256'][:10]
        if key in known:continue
        day=info['taken'][:10].replace(':','-');group=info['camera']+'|'+day
        split=groups.setdefault(group,'train')
        data['cases'].append({'id':key,'image':render['png'],'camera':info['camera'],
            'session':group,'leakage_group':group,'split':split,'raw_source':render['raw'],
            'raw_sha256':render['raw_sha256'],'render_record_sha256':sha256(path),
            'date_hint':info['taken'],'date_hint_method':info['method']})
        known.add(key)
    families=identify_captures(data['cases'])
    data['previous_catalog_sha256']=sha256(previous)
    data['requested_inventory_sha256']=sha256(inventory)
    data['capture_policy']='Same camera, timestamp and camera basename identify export variants; burst filenames remain distinct. Human grouping audit required.'
    write_json(output,data)
    print('Catalog:',len(data['cases']),'image files,',len(families),'identified captures; all prior splits preserved.')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('previous',type=Path);p.add_argument('renders',type=Path);p.add_argument('inventory',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();register(a.previous,a.renders,a.inventory,a.output)
