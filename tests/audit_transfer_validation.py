"""Read-only non-test source audit; visual similarity flags are never proof of independence."""
import argparse
import datetime
import json
from pathlib import Path
import time
import hashlib
import numpy as np
from PIL import Image,ImageDraw
import psutil
from click_segmentation import read_rgb,sha256,write_json


def accessible_cases(inventory):
    # A test entry is filtered before even resolving/stat-ing its source path.
    return [r for r in inventory['candidates'] if r['role'] not in ('locked_test','quarantined_reserved_event')]


def signatures(rgb):
    with Image.fromarray(rgb) as image:
        small=np.array(image.convert('L').resize((9,8),Image.Resampling.BILINEAR))
        bits=(small[:,1:]>small[:,:-1]).reshape(-1)
        value=0
        for bit in bits:value=(value<<1)|int(bit)
        color=np.array(image.resize((8,8),Image.Resampling.BILINEAR)).astype(np.float32)/255
    return {'dhash64':f'{value:016x}','rgb8':color.tolist(),
            'proxy_sha256':hashlib.sha256(rgb.tobytes()).hexdigest()}


def potential_pairs(records):
    result=[]
    for i,a in enumerate(records):
        for b in records[i+1:]:
            if 'validation_candidate_pending_review' not in (a['role'],b['role']):continue
            distance=(int(a['dhash64'],16)^int(b['dhash64'],16)).bit_count()
            exact=(a['source_sha256']==b['source_sha256'] or a['proxy_sha256']==b['proxy_sha256'] or a['capture_id']==b['capture_id'])
            if not exact and distance>6:continue
            same_group=a['leakage_group']==b['leakage_group']
            result.append({'a':a['id'],'b':b['id'],'a_image':a['image'],'b_image':b['image'],
                'same_group':same_group,'dhash64_distance':distance,'exact_identity_signal':exact,
                'color_rmse':float(np.sqrt(((np.array(a['rgb8'])-np.array(b['rgb8']))**2).mean())),
                'priority':'within_group_similarity' if same_group else ('blocking_identity' if exact else 'inspect_visual_similarity')})
    return result


def run(inventory,output,assets):
    inventory,output,assets=Path(inventory),Path(output),Path(assets)
    if output.exists():raise FileExistsError(output)
    root=(Path.cwd()/'build-patch_detection').resolve();destination=assets.resolve()
    if destination==root or not destination.is_relative_to(root):raise ValueError('Unsafe audit asset path')
    assets.mkdir(exist_ok=False)
    data=json.loads(inventory.read_text(encoding='utf-8'));started=time.perf_counter();records=[];errors=[];thumbs=[]
    for row in accessible_cases(data):
        if time.perf_counter()-started>600 or psutil.virtual_memory().percent>=92:
            raise RuntimeError('Audit time/global-memory budget exceeded')
        try:
            source=Path(row['image'])
            with Image.open(source) as image:
                exif=image.getexif()
                details=exif.get_ifd(34665) if 34665 in exif else {}
                taken=details.get(36867);camera=exif.get(272)
            rgb,metadata=read_rgb(source,64)
            record={**row,**signatures(rgb),'source_sha256':sha256(source),
                    'oriented_size':metadata['oriented_source_size'],
                    'exif_model':camera,'exif_original_time':taken,
                    'original_date_matches_declared_group':None if not taken else taken[:10].replace(':','-')==row['leakage_group'].split('|')[-1]}
            records.append(record)
            if row['role']=='validation_candidate_pending_review':
                # RGB-only, deliberately no mask or teacher proposal.
                with Image.open(source) as image:
                    from PIL import ImageOps
                    image=ImageOps.exif_transpose(image).convert('RGB');image.thumbnail((260,190))
                    tile=Image.new('RGB',(280,230),'#242a32');tile.paste(image,((280-image.width)//2,4))
                    draw=ImageDraw.Draw(tile);draw.text((6,197),source.name,fill='white')
                    draw.text((6,213),row['leakage_group'].split('|')[-1],fill='white')
                    thumbs.append(tile)
        except Exception as exc:
            errors.append({'id':row['id'],'image':row.get('image'),'error':type(exc).__name__+': '+str(exc)})
    pairs=potential_pairs(records)
    board=None
    if thumbs:
        board=assets/'validation-source-contact-sheet.png'
        canvas=Image.new('RGB',(840,230*((len(thumbs)+2)//3)),'#171c23')
        for i,tile in enumerate(thumbs):canvas.paste(tile,((i%3)*280,(i//3)*230))
        with board.open('xb') as stream:canvas.save(stream,format='PNG')
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'inventory':str(inventory.resolve()),'inventory_sha256':sha256(inventory),'tool_sha256':sha256(__file__),
        'records':records,'errors':errors,'potential_pairs':pairs,
        'proxy_policy':'ICC/orientation normalized, max-side64, dHash64 distance<=6 flags for review, not a certified duplicate detector',
        'contact_sheet':str(board) if board else None,'contact_sheet_sha256':sha256(board) if board else None,
        'test_cases_opened':0,'models_applied':False,'annotations_changed':False,'catalog_changed':False,
        'candidate_validation_pixels_opened_for_source_audit':True,
        'independent_validation_qualified':False,'wall_seconds':time.perf_counter()-started,
        'limits':['Exact identity conflicts block a new independent validation; similarity is only a review flag',
                  'Different crops/rotations/lighting and cross-camera same events may evade this check',
                  'EXIF original-date absence is not proof of correct grouping',
                  'Test source pixels are deliberately not compared; final partition audit still required']}
    write_json(output,result);return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('inventory',type=Path)
    parser.add_argument('output',type=Path);parser.add_argument('assets',type=Path);args=parser.parse_args()
    result=run(args.inventory,args.output,args.assets)
    print('Audited',len(result['records']),'errors',len(result['errors']),'potential pairs',len(result['potential_pairs']))
