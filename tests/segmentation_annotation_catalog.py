"""Propose a session-separated manual annotation queue from the metadata inventory."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path

from click_segmentation import sha256, write_json


def build(inventory, roots, explored_sessions):
    groups = defaultdict(list)
    for row in inventory['records']:
        if row.get('session') and row.get('width', 1)*row.get('height', 1) <= 40_000_000:
            groups[row['session']].append(row)
    cases, summary = [], []
    for session, rows in sorted(groups.items()):
        # Deduplicate export variants of the same capture before choosing spaced views.
        captures = {}
        for row in sorted(rows,key=lambda r:(r.get('taken') or '',r['root'],r['relative_path'])):
            captures.setdefault(row.get('taken'),row)
        unique=list(captures.values())
        reserved = int(hashlib.sha256(('ipr-b5-d2-split-v001|'+session).encode()).hexdigest()[:8],16)%5==0
        split='reserve' if reserved and session not in explored_sessions else 'development'
        indices=sorted({0,len(unique)-1})
        for index in indices:
            row=unique[index]
            root=Path(roots[row['root']]).resolve()
            image=(root/row['relative_path']).resolve()
            if not image.is_relative_to(root) or not image.is_file():
                raise ValueError('Inventory path is outside its approved root or missing')
            case_id=hashlib.sha256((session+'|'+row['root']+'|'+row['relative_path']).encode()).hexdigest()[:20]
            cases.append({'id':case_id,'image':str(image),'camera':row['camera'],
                'session':session,'split':split,
                'source_hint':{'camera':row['camera'],'taken':row.get('taken')}})
        summary.append({'session':session,'split':split,'capture_count_after_timestamp_dedup':len(unique),
            'selected_photos':len(indices),'previously_explored':session in explored_sessions})
    cases.sort(key=lambda c:(c['split']=='reserve',c['camera'],c['session'],c['id']))
    return {'schema_version':1,'policy':'Capture day/camera groups; first and last distinct EXIF capture timestamp; no pixel quality selection',
        'split_policy':'SHA-256 ipr-b5-d2-split-v001 modulo 5; explored pilot groups forced to development; proposed, manual grouping review required',
        'cases':cases},summary


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory',type=Path)
    parser.add_argument('exploratory_manifest',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--root',action='append',required=True,help='alias=directory')
    args=parser.parse_args()
    inventory=json.loads(args.inventory.read_text(encoding='utf-8'))
    explored={r['session'] for r in json.loads(args.exploratory_manifest.read_text(encoding='utf-8'))['cases']}
    catalog,groups=build(inventory,dict(entry.split('=',1) for entry in args.root),explored)
    catalog['inventory_sha256']=sha256(args.inventory);catalog['groups']=groups
    write_json(args.output,catalog)
