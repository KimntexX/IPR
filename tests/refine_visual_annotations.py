"""Native, densely traced visual drafts; preserve user revisions and AI origin."""
import argparse
import datetime
import hashlib
import json
from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import read_rgb, sha256, write_json
from segmentation_training_corpus import CorpusStore


def fill_shapes(size, shapes):
    image=Image.new('L',size)
    draw=ImageDraw.Draw(image)
    for shape in shapes:
        if len(shape)<3 or not all(np.isfinite([x,y]).all() and 0<=x<=1 and 0<=y<=1 for x,y in shape):
            raise ValueError('Invalid normalized visual contour')
        draw.polygon([(round(x*(size[0]-1)),round(y*(size[1]-1))) for x,y in shape],fill=255)
    return image


def local_extrema(mask,radius):
    """Separable square min/max; bounded arrays, no per-pixel rank sorting."""
    lo=mask.copy();hi=mask.copy()
    for shift in range(1,radius+1):
        np.minimum(lo[:,shift:],mask[:,:-shift],out=lo[:,shift:])
        np.minimum(lo[:,:-shift],mask[:,shift:],out=lo[:,:-shift])
        np.maximum(hi[:,shift:],mask[:,:-shift],out=hi[:,shift:])
        np.maximum(hi[:,:-shift],mask[:,shift:],out=hi[:,:-shift])
    lower=lo.copy();upper=hi.copy()
    for shift in range(1,radius+1):
        np.minimum(lower[shift:],lo[:-shift],out=lower[shift:])
        np.minimum(lower[:-shift],lo[shift:],out=lower[:-shift])
        np.maximum(upper[shift:],hi[:-shift],out=upper[shift:])
        np.maximum(upper[:-shift],hi[shift:],out=upper[:-shift])
    return lower,upper


def extend_hair(mask,regions,rgb):
    """Local, declared RGB guidance for gold/brown strands; no learned model.

    Only candidate pixels connected to the existing person are retained. Weak
    color evidence stays unknown, rather than being promoted to foreground.
    """
    if rgb is None or rgb.shape!=(*mask.shape,3):raise ValueError('Native RGB required for hair guidance')
    for region in regions:
        roi=np.asarray(fill_shapes((mask.shape[1],mask.shape[0]),region['polygons']))!=0
        yy,xx=np.where(roi)
        if not len(xx):continue
        x0,x1=int(xx.min()),int(xx.max())+1;y0,y1=int(yy.min()),int(yy.max())+1
        color=rgb[y0:y1,x0:x1].astype(np.int16);r,g,b=np.moveaxis(color,-1,0)
        support=roi[y0:y1,x0:x1]
        def matches(thresholds):
            rg,gb,rb=thresholds
            return support & (r-g>=rg)&(g-b>=gb)&(r-b>=rb)
        weak=matches(region['weak_rgb_differences']);strong=matches(region['strong_rgb_differences'])
        local=mask[y0:y1,x0:x1];seen=np.zeros(weak.shape,bool)
        sy,sx=np.where(weak & (local==255));queue=deque(zip(sy.tolist(),sx.tolist()))
        seen[sy,sx]=True
        while queue:
            y,x=queue.popleft()
            for dy in (-1,0,1):
                for dx in (-1,0,1):
                    ny,nx=y+dy,x+dx
                    if 0<=ny<weak.shape[0] and 0<=nx<weak.shape[1] and weak[ny,nx] and not seen[ny,nx]:
                        seen[ny,nx]=True;queue.append((ny,nx))
        local[seen & strong]=255
        local[seen & ~strong & (local!=255)]=128
    return mask


def fine_mask(spec,rgb=None):
    size=tuple(spec['native_size'])
    mask=np.array(fill_shapes(size,spec['polygons']))
    holes=np.asarray(fill_shapes(size,spec.get('holes',[])))
    mask[holes!=0]=0
    if spec.get('scene_model'):
        from scene_annotation_masks import branch_silhouette
        if rgb is None:raise ValueError('Native RGB required for scene model')
        roi=np.asarray(fill_shapes(size,spec['scene_model']['roi_polygons']))!=0
        mask=branch_silhouette(rgb,roi,spec['scene_model']['parameters'])
    for region in spec.get('dark_fringe',[]):
        from scene_annotation_masks import extend_dark_fringe
        roi=np.asarray(fill_shapes(size,region['polygons']))!=0
        mask=extend_dark_fringe(mask,rgb,roi,region['parameters'])
    if spec.get('strokes'):
        painted=Image.fromarray(mask);draw=ImageDraw.Draw(painted)
        for stroke in spec['strokes']:
            draw.line([(round(x*(size[0]-1)),round(y*(size[1]-1))) for x,y in stroke['points']],
                      fill=255,width=stroke['width_px'],joint='curve')
        mask=np.array(painted)
    if spec.get('background_strokes'):
        painted=Image.fromarray(mask);draw=ImageDraw.Draw(painted)
        for stroke in spec['background_strokes']:
            draw.line([(round(x*(size[0]-1)),round(y*(size[1]-1))) for x,y in stroke['points']],
                      fill=0,width=stroke['width_px'],joint='curve')
        mask=np.array(painted)
    # Explicit exclusions remain excluded after any appearance-based extension.
    mask[holes!=0]=0
    if spec.get('hair_guidance'):mask=extend_hair(mask,spec['hair_guidance'],rgb)
    binary=mask.copy()
    # Compute the actual union boundary. Overlapping polygons must not leave
    # spurious uncertain seams through the inside of the person.
    radius=spec.get('uncertainty_px',2)
    if not isinstance(radius,int) or not 1<=radius<=8:raise ValueError('Invalid edge uncertainty')
    inner,outer=local_extrema(binary,radius)
    mask[outer!=inner]=128
    radius=spec.get('unknown_band_radius_px',6)
    if not isinstance(radius,int) or not 1<=radius<=12:raise ValueError('Invalid hair uncertainty')
    if spec.get('unknown_polygons'):
        possible=np.asarray(fill_shapes(size,spec['unknown_polygons']))!=0
        inner,outer=local_extrema(binary,radius)
        mask[possible & (outer!=inner)]=128
    if spec.get('uncertain_regions'):
        unknown=np.asarray(fill_shapes(size,spec['uncertain_regions']))!=0
        mask[unknown]=128
    if not np.any(mask==255):raise ValueError('Empty refined object')
    return mask


def check_parent(store,spec):
    rows=store.revisions(spec['case_id'])
    row=next((r for r in rows if r['object_id']==spec['object_id']),None)
    if not row:raise ValueError('Parent annotation is absent')
    if sha256(row['truth'])!=row['truth_sha256']:raise ValueError('Parent mask changed on disk')
    if (row['revision']!=spec['parent_revision'] or row['truth_sha256']!=spec['parent_truth_sha256']
            or row['status']!='preannotated_ai' or row.get('human_verified')):
        raise ValueError('User revision protected; import this proposal manually if desired')
    return row


def with_occlusions(spec,by_id,rgb=None,active=()):
    if spec['object_id'] in active:raise ValueError('Cyclic foreground occlusion dependency')
    if spec.get('existing_mask'):
        source=spec['existing_mask']
        if sha256(source['path'])!=source['sha256']:raise ValueError('Fixed mask dependency changed')
        with Image.open(source['path']) as image:
            if image.mode!='L' or list(image.size)!=spec['native_size']:raise ValueError('Invalid fixed mask dependency')
            mask=np.array(image)
        if not np.isin(mask,[0,128,255]).all():raise ValueError('Invalid fixed mask labels')
    elif spec.get('complement_of'):
        other=by_id[spec['complement_of']]
        if other['case_id']!=spec['case_id']:raise ValueError('Invalid complement dependency')
        source=with_occlusions(other,by_id,rgb,(*active,spec['object_id']))
        mask=np.where(source==128,128,255-source).astype(np.uint8)
    else:mask=fine_mask(spec,rgb)
    for object_id in spec.get('subtract_objects',[]):
        foreground=by_id[object_id]
        if foreground['case_id']!=spec['case_id'] or foreground['native_size']!=spec['native_size']:
            raise ValueError('Invalid foreground occlusion dependency')
        occlusion=with_occlusions(foreground,by_id,rgb,(*active,spec['object_id']))
        mask[occlusion==255]=0
        mask[(occlusion==128)&(mask!=0)]=128
    return mask


def run(guide_path,catalog_path,drafts,output,reviews,import_drafts=False):
    guide=json.loads(guide_path.read_text(encoding='utf-8'))
    drafts.mkdir(parents=True,exist_ok=False)
    store=CorpusStore(catalog_path,output,reviews)
    records=[]
    all_specs=[*guide['objects'],*guide.get('dependencies',[])]
    by_id={spec['object_id']:spec for spec in all_specs}
    if len(by_id)!=len(all_specs):raise ValueError('Repeated object in refinement guide')
    # Fail before writing any revisions if a user has edited a parent.
    if import_drafts:
        for spec in guide['objects']:check_parent(store,spec)
        for dep in guide.get('dependencies',[]):
            latest=next((r for r in store.revisions(dep['case_id']) if r['object_id']==dep['object_id']),None)
            if not latest or latest['revision']!=dep['expected_revision'] or latest['truth_sha256']!=dep['existing_mask']['sha256']:
                raise ValueError('User changed an occlusion dependency')
    for spec in guide['objects']:
        case=store.cases[spec['case_id']]
        if case['split']=='test' or not case.get('vision_assistance_allowed'):
            raise ValueError('Visual assistance not allowed for this case')
        if sha256(case['image'])!=spec['source_sha256']:raise ValueError('Source changed')
        parent=check_parent(store,spec)
        rgb,_=read_rgb(case['image'],100000)
        mask=with_occlusions(spec,by_id,rgb)
        if tuple(spec['native_size'])!=store.source_size(case):raise ValueError('Native size changed')
        token=hashlib.sha256((sha256(guide_path)+'|'+spec['object_id']).encode()).hexdigest()[:32]
        folder=drafts/token;folder.mkdir()
        path=folder/'prediction-analysis.png';Image.fromarray(mask).save(path)
        prep={'method':'codex_visual_native_v001','refinement':guide['refinement'],
              'model_identity':'Codex vision; exact runtime model version unavailable',
              'candidate_model_used':False,'image_generation_used':False,'is_human_reference':False,
              'guide_sha256':sha256(guide_path),'tool_sha256':sha256(__file__),
              'parent_revision':parent['revision'],'parent_truth_sha256':parent['truth_sha256'],
              'crop_provenance':spec['crop_provenance'],'semantic_extent':spec['extent'],
              'feedback_sha256':guide.get('feedback_sha256'),
              'appearance_guidance':spec.get('hair_guidance',[]),
              'scene_model':spec.get('scene_model'),'dark_fringe':spec.get('dark_fringe',[]),
              'occlusion_dependencies':spec.get('subtract_objects',[]),
              'limitation':'Visual geometry and declared local image-analysis aids; human correction and review required.'}
        record={'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
                'source_sha256':spec['source_sha256'],'prediction_sha256':sha256(path),
                'analysis_size':spec['native_size'],'model_sha256':None,'target':spec['name'],
                'ai_preparation':prep}
        write_json(folder/'review.json',record)
        crop=spec['crop_provenance']['native_crop']
        x0,y0,x1,y1=crop
        for key,values in [('new',mask),('previous',None)]:
            if values is None:
                with Image.open(parent['truth']) as im:values=np.array(im)
            region=Image.fromarray(rgb[y0:y1,x0:x1]);region.thumbnail((1400,1400))
            small=np.asarray(Image.fromarray(values[y0:y1,x0:x1]).resize(region.size,Image.Resampling.NEAREST))
            overlay=np.array(region).astype(np.float32)
            for label,color in ((255,[0,210,235]),(128,[245,164,54])):
                active=small==label;overlay[active]=.6*overlay[active]+.4*np.asarray(color)
            Image.fromarray(overlay.astype(np.uint8)).save(folder/(key+'.jpg'),quality=95)
        saved=None
        if import_drafts:
            # Recheck immediately before saving, so a user correction is not
            # superseded by a long-running draft preparation.
            check_parent(store,spec)
            store.proposals[token]=(folder/'review.json',record)
            from preannotate_vision_geometry import foreground_click
            anchor=parent['points'][0] if parent['points'] else [.5,.5]
            click=foreground_click(mask,anchor)
            saved=store.save({'case_id':spec['case_id'],'object_id':spec['object_id'],
                'source_sha256':spec['source_sha256'],'seed_id':token,'name':spec['name'],
                'category':parent['category'],'extent':spec['extent'],'status':'preannotated_ai',
                'human_verified':False,'reviewer':'','difficulty':'bord-fin',
                'entries':[{'kind':'click','label':1,'points':[click]}]})
        with Image.open(parent['truth']) as im:old=np.asarray(im)
        union=np.count_nonzero((mask==255)|(old==255))
        records.append({'case_id':case['id'],'object_id':spec['object_id'],'seed_id':token,
             'mask':str(path.resolve()),'mask_sha256':sha256(path),
             'change_pixels':int(np.count_nonzero(mask!=old)),
             'overlap_with_previous_iou':float(np.count_nonzero((mask==255)&(old==255))/union),
             'foreground_pixels':int(np.count_nonzero(mask==255)),
             'uncertain_pixels':int(np.count_nonzero(mask==128)),
             'visual_vertices':sum(len(p) for k in ('polygons','holes') for p in spec[k]),'saved':saved})
        del rgb,mask,old
    result={'schema_version':2,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
            'guide_sha256':sha256(guide_path),'catalog_sha256':sha256(catalog_path),
            'imported':import_drafts,'records':records,
            'warning':'Overlap with previous draft measures change, never accuracy against human truth.'}
    write_json(drafts/'result.json',result)
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('guide','catalog','drafts','output','reviews'):parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--import-drafts',action='store_true')
    a=parser.parse_args();r=run(a.guide,a.catalog,a.drafts,a.output,a.reviews,a.import_drafts)
    print(json.dumps({'objects':len(r['records']),'imported':r['imported']}))


if __name__=='__main__':main()
