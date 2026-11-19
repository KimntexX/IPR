"""Post-pilot read-only render/diagnostic; no fit, threshold search or model choice."""
import argparse
import collections
import datetime
import html
import json
from pathlib import Path
import torch
import numpy as np
from PIL import Image, ImageDraw
from click_segmentation import sha256, write_json
from conv_segmentation_data import load_example
from prompted_conv_segmenter import MODEL_ID, PromptedConvSegmenter, prompt_maps


def overlay(rgb, mask):
    result=rgb.copy()
    result[mask]=(result[mask]*.5+np.array([0,210,240])*.5).astype(np.uint8)
    return Image.fromarray(result)


def run(runs_path, baseline_path, output, assets):
    output,assets=Path(output),Path(assets)
    if output.exists():raise FileExistsError(output)
    assets.mkdir(exist_ok=False)
    torch.set_num_threads(4)
    torch.use_deterministic_algorithms(True)
    entries=json.loads(Path(runs_path).read_text(encoding='utf-8'))
    models=[];results=[];exposure=[]
    for entry in entries:
        result=json.loads(Path(entry['result']).read_text(encoding='utf-8'))
        if result['completion']!='complete':raise ValueError('Completed seed required')
        if sha256(result['checkpoint'])!=result['checkpoint_sha256']:raise ValueError('Checkpoint changed')
        checkpoint=torch.load(result['checkpoint'],map_location='cpu',weights_only=True)
        if checkpoint.get('model_id') != MODEL_ID:
            raise ValueError('Checkpoint architecture differs; use its recorded Git source revision')
        model=PromptedConvSegmenter().eval();model.load_state_dict(checkpoint['model']);models.append(model)
        results.append(result)
        exposure.append(collections.Counter(r['object_id'] for r in result['steps']))
    plan=json.loads(Path(entries[0]['plan']).read_text(encoding='utf-8'))
    manifest=Path(plan['manifest'])
    if sha256(manifest)!=results[0]['manifest_sha256']:raise ValueError('Manifest changed')
    rows=json.loads(manifest.read_text(encoding='utf-8'))['objects']
    if any(r['split']=='test' for r in rows):raise ValueError('No final test allowed')
    baseline=json.loads(Path(baseline_path).read_text(encoding='utf-8'))
    sam={r['object_id']:r for r in baseline['records'] if r['mode']=='sam21_tiny'}
    report=['<!doctype html><html lang="fr"><meta charset="utf-8"><title>B5 — premier pilote convolutif</title><style>body{font:17px/1.5 system-ui;background:#222831;color:#eee;margin:25px}img{max-width:100%}a{color:#9cf}section{margin:40px 0}</style><h1>Premier pilote convolutif — résultats non validés</h1><p>Les masques CNN sont les sorties après 1 024 pas, sans correction. Cyan = pixels sélectionnés. Colonnes : photo, référence humaine, CNN 1729, CNN 2718, témoin SAM si validation. Les mesures sont sur la grille 512 avec padding, pas en pleine définition.</p>']
    records=[];cache={}
    with torch.inference_mode():
        for row in rows:
            image,truth,guides=load_example(row,512,cache)
            rgb=(image[0].permute(1,2,0).numpy()*255).round().astype(np.uint8)
            target=truth[0,0].numpy()==255;valid=truth[0,0].numpy()!=128
            predictions=[];record={'object_id':row['object_id'],'name':row['name'],
                'case_id':row['case_id'],'split':row['split'],'foreground_pixels_512':int(target.sum()),'seeds':[]}
            for i,model in enumerate(models):
                logits=model(image,guides);pred=logits[0,0].numpy()>=0;predictions.append(pred)
                intersection=int((pred&target&valid).sum());union=int(((pred|target)&valid).sum())
                record['seeds'].append({'seed':entries[i]['seed'],'training_draws':exposure[i][row['object_id']],
                    'predicted_pixels':int((pred&valid).sum()),'intersection':intersection,'union':union,
                    'iou_512_letterbox':intersection/union if union else None})
            panels=[Image.fromarray(rgb),overlay(rgb,target)]+[overlay(rgb,p) for p in predictions]
            labels=['Photo','Reference humaine']+['CNN '+str(e['seed']) for e in entries]
            if row['object_id'] in sam:
                item=sam[row['object_id']]
                if sha256(item['prediction'])!=item['prediction_sha256']:raise ValueError('Witness prediction changed')
                panels.append(overlay(rgb,np.load(item['prediction'],allow_pickle=False)))
                labels.append('SAM temoin')
            sheet=Image.new('RGB',(len(panels)*320,350),'#222831');draw=ImageDraw.Draw(sheet)
            for j,panel in enumerate(panels):
                panel=panel.resize((315,315),Image.Resampling.NEAREST)
                sheet.paste(panel,(j*320,25));draw.text((j*320,4),labels[j],fill='white')
            file=row['object_id']+'.jpg';sheet.save(assets/file,quality=92)
            report.append('<section><h2>'+html.escape(Path(row['image']).name+' — '+row['name'])+'</h2><p>'+row['split']+' ; '+html.escape(str(record['seeds']))+'</p><a href="'+file+'"><img src="'+file+'"></a></section>')
            records.append(record)
    # One architecture diagnostic, train photo only, no truth-guided prompts.
    row=next(r for r in rows if r['split']=='train')
    image,_,_=load_example(row,512,cache)
    g1=prompt_maps([[.2,.5]],[1],512,512);g2=prompt_maps([[.8,.5]],[1],512,512)
    diagnostics=[]
    with torch.inference_mode():
        for i,model in enumerate(models):
            delta=(model(image,g1)-model(image,g2)).abs()[0,0]
            changed=delta>0;yy,xx=torch.where(changed)
            diagnostics.append({'seed':entries[i]['seed'],'train_capture_id':row['capture_id'],
                'prompts':[[.2,.5],[.8,.5]],'max_logit_change':float(delta.max()),
                'changed_pixels':int(changed.sum()),'unchanged_pixels':int((~changed).sum()),
                'changed_bbox_xyxy': [int(xx.min()),int(yy.min()),int(xx.max())+1,int(yy.max())+1] if len(xx) else None,
                'top_128_rows_max_change':float(delta[:128].max()),
                'meaning':'Moving the click changes outputs locally in this case; not a complete proof of all possible dependencies'})
    (assets/'index.html').write_text(''.join(report),encoding='utf-8')
    result={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'tool_sha256':sha256(__file__),'input_results':[{'path':e['result'],'sha256':sha256(e['result'])} for e in entries],
        'manifest_sha256':sha256(manifest),'records':records,'guide_diagnostic':diagnostics,
        'training_started':False,'final_test_opened':False,'user_masks_modified':False,
        'limits':['Post-hoc descriptive diagnostic, no new checkpoint selection or model tuning',
                  'No proof that adding parameters or data alone fixes these failures',
                  'Visuals at 512 only, no native contour qualification']}
    write_json(output,result);return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for arg in ['runs','baselines','output','assets']:p.add_argument(arg,type=Path)
    a=p.parse_args();run(a.runs,a.baselines,a.output,a.assets)
