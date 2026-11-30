"""Read Canon metadata and embedded JPEGs for a private annotation queue only."""
import argparse
import io
import json
from pathlib import Path
import struct

from PIL import Image, ImageDraw

from click_segmentation import write_json


def canon_header(prefix):
    offset=prefix.find(b'CMT1')+4
    if offset<4 or prefix[offset:offset+2] not in {b'II',b'MM'}:raise ValueError('Missing Canon CMT1 TIFF header')
    if offset+8>len(prefix):raise ValueError('Truncated TIFF header')
    order='<' if prefix[offset:offset+2]==b'II' else '>'
    if struct.unpack_from(order+'H',prefix,offset+2)[0]!=42:raise ValueError('Invalid TIFF marker')
    start=offset+struct.unpack_from(order+'I',prefix,offset+4)[0]
    if start<offset+8 or start+2>len(prefix):raise ValueError('Invalid TIFF directory offset')
    count=struct.unpack_from(order+'H',prefix,start)[0]
    if count>1024:raise ValueError('Excessive TIFF field count')
    if start+2+12*count+4>len(prefix):raise ValueError('Truncated TIFF directory')
    values={}
    for index in range(count):
        entry=start+2+12*index
        tag,kind,n,value=struct.unpack_from(order+'HHII',prefix,entry)
        if kind==2 and 0<n<=1024:
            pos=entry+8 if n<=4 else offset+value
            raw=prefix[pos:pos+n]
            if len(raw)!=n:raise ValueError('Truncated ASCII metadata')
            values[tag]=raw.rstrip(b'\0').decode('ascii',errors='replace')
        elif kind in {3,4} and n==1:
            values[tag]=struct.unpack_from(order+('H' if kind==3 else 'I'),prefix,entry+8)[0]
    return {'camera':values.get(272),'taken':values.get(306),'orientation':values.get(274,1),
            'sensor_size':[values.get(256),values.get(257)],'method':'Canon CMT1 TIFF IFD, read-only'}


def preview(prefix, orientation):
    candidates=[];cursor=0
    for _ in range(32):
        start=prefix.find(b'\xff\xd8\xff',cursor)
        if start<0:break
        cursor=start+3
        try:
            with Image.open(io.BytesIO(prefix[start:])) as im:
                if im.format=='JPEG' and im.width*im.height<=40_000_000:
                    candidates.append((im.width*im.height,start))
        except (OSError,ValueError):pass
    for _,start in sorted(candidates,reverse=True):
        try:
            with Image.open(io.BytesIO(prefix[start:])) as im:
                own=im.getexif().get(274)
                value=own or orientation
                im=im.convert('RGB')
                transposes={2:Image.Transpose.FLIP_LEFT_RIGHT,3:Image.Transpose.ROTATE_180,
                    4:Image.Transpose.FLIP_TOP_BOTTOM,5:Image.Transpose.TRANSPOSE,
                    6:Image.Transpose.ROTATE_270,7:Image.Transpose.TRANSVERSE,8:Image.Transpose.ROTATE_90}
                if value in transposes:im=im.transpose(transposes[value])
                im.thumbnail((360,480),Image.Resampling.LANCZOS)
                return im.copy()
        except (OSError,ValueError):pass
    raise ValueError('No complete embedded JPEG in the prefix')


def run(source,output):
    output.mkdir(parents=True,exist_ok=True);records=[];variants=[]
    for path in sorted(source.glob('*.CR3')):
        stem=path.stem
        if not stem.startswith('6V1A'):continue
        if not stem[4:].isdigit():
            variants.append({'file':path.name,'role':'related variant; never an independent split'});continue
        number=int(stem[4:])
        if not (9425<=number<=9616 or 278<=number<=643):continue
        with path.open('rb') as f:prefix=f.read(4*1024**2)
        metadata=canon_header(prefix);group='climbing' if number>=9425 else 'outdoor'
        record={'file':path.name,'bytes':path.stat().st_size,'series':group,**metadata,
            'annotation_status':'queued, not certified exhaustive'}
        try:
            image=preview(prefix,metadata['orientation']);image.save(output/(stem+'.jpg'),quality=85)
            record['survey_preview']=stem+'.jpg'
        except ValueError as error:record['preview_error']=str(error)
        records.append(record)
    # These contact sheets do not become model inputs or training sources.
    for group in ['climbing','outdoor']:
        selected=[r for r in records if r['series']==group]
        for first in range(0,len(selected),12):
            page=Image.new('RGB',(1440,1530),'#222831');draw=ImageDraw.Draw(page)
            for i,row in enumerate(selected[first:first+12]):
                x=(i%4)*360;y=(i//4)*510;draw.text((x+8,y+6),row['file'],fill='white')
                if row.get('survey_preview'):
                    with Image.open(output/row['survey_preview']) as image:page.paste(image,(x+(360-image.width)//2,y+25))
            page.save(output/f'{group}-{first//12+1:02d}.jpg',quality=90)
    target=output/'queue-v001.json'
    write_json(target,{'schema_version':1,'scope':'All requested canonical RAWs; embedded previews for visual queue only',
        'not_training_sources':True,'records':records,'variants':variants})
    print('Inventory:',len(records),'RAWs,',len(variants),'related variants; no RAW modified.',flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('source',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();run(a.source,a.output)
