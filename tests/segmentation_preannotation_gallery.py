"""Build a private offline review gallery from immutable corpus annotations."""
import argparse
import base64
import html
import io
import json
from pathlib import Path

import numpy as np
from PIL import Image

from click_segmentation import read_rgb
from segmentation_training_corpus import CATEGORIES


def data_url(image, format='PNG'):
    with io.BytesIO() as stream:
        image.save(stream,format=format)
        return 'data:image/'+format.lower()+';base64,'+base64.b64encode(stream.getvalue()).decode()


def mask_overlay(path, size):
    with Image.open(path) as image:
        mask=np.array(image.resize(size,Image.Resampling.NEAREST))
    overlay=np.zeros((*mask.shape,4),np.uint8)
    overlay[mask==255]=[0,210,255,150];overlay[mask==128]=[255,180,20,150]
    return data_url(Image.fromarray(overlay))


def human_review_confirmed(row):
    return (row.get('status')=='reviewed' and row.get('human_verified') is True
            and bool(row.get('reviewer')) and row.get('segmentation_eligible') is True)


def run(catalog, annotations, output, audit=None):
    output.mkdir(parents=True,exist_ok=True)
    cases=json.loads(catalog.read_text(encoding='utf-8'))['cases'];latest={};masks={};prepared_cases=set()
    audited={r['object_id']:r for r in json.loads(audit.read_text(encoding='utf-8'))['objects']} if audit else {}
    for path in annotations.glob('*/annotation.json'):
        row=json.loads(path.read_text(encoding='utf-8'));key=row['object_id']
        masks[row['truth_sha256']]=row['truth']
        if (row.get('seed') or {}).get('ai_preparation'):prepared_cases.add(row['case_id'])
        if key not in latest or row['revision']>latest[key]['revision']:latest[key]=row
    index=[]
    for case in cases:
        if case['id'] not in prepared_cases:continue
        rows=[row for row in latest.values() if row['case_id']==case['id']]
        if not rows:continue
        rgb,_=read_rgb(case['image'],1024);layers=[]
        for row in sorted(rows,key=lambda r:(r['category'],r['name'])):
            baseline=audited.get(row['object_id']);previous=None;audit_label='Non audité';audit_notes='';post_notes=''
            if baseline:
                review=baseline['visual_review'];audit_notes=review['notes']
                labels={'needs_refinement':'Défaut à reprendre','needs_boundary_review':'Bords à reprendre',
                        'plausible_draft':'Globalement plausible, à relire','dependency_review':'Exclusions à reprendre',
                        'scope_review':'Périmètre à confirmer'}
                audit_label=labels[review['status']]
                if baseline['mask_sha256']!=row['truth_sha256']:
                    previous=mask_overlay(masks[baseline['mask_sha256']],(rgb.shape[1],rgb.shape[0]))
                    audit_label='Proposition révisée, à contrôler'
                post=baseline.get('post_review')
                if post and post['mask_sha256']==row['truth_sha256']:
                    post_notes=post['notes']
                    audit_label=('Proposition révisée — ' if previous else '')+labels[post['status']]
            preparation=(row.get('seed') or {}).get('ai_preparation') or {}
            if row['status']=='reviewed':
                if human_review_confirmed(row):
                    audit_label='Relu par '+row['reviewer']
                    post_notes='Relecture humaine enregistrée. Masque admissible à l’export de segmentation ; inventaire exhaustif de la photo à vérifier séparément.'
                else:
                    audit_label='État de relecture incohérent'
                    post_notes='Confirmation humaine, auteur ou admissibilité absents : vérifier les données avant utilisation.'
            elif row['status']=='corrected':
                audit_label='Corrigé, en attente de relecture'
                post_notes='Correction enregistrée ; cet objet n’est pas encore validé pour l’export des références.'
            elif row['status']=='draft':
                audit_label='Brouillon, exclu des références'
                post_notes='Travail conservé sans validation humaine. Un exemple regroupant plusieurs objets reste hors des références individuelles.'
            layers.append({'name':row['name'],'category':CATEGORIES[row['category']],
                'status':row['status'],'object_id':row['object_id'],
                'extent':row['extent'],'method':preparation.get('method','manuel sans proposition'),
                'notes':preparation.get('notes',[]),
                'audit_label':audit_label,'audit_notes':audit_notes,'post_notes':post_notes,'previous_overlay':previous,
                'overlay':mask_overlay(row['truth'],(rgb.shape[1],rgb.shape[0]))})
        scene=Path(case['image']).stem;filename=scene+'.html'
        encoded=json.dumps(layers,ensure_ascii=False).replace('<',chr(92)+'u003c')
        page='''<!doctype html><html lang="fr"><meta charset="utf-8"><title>Relecture des annotations</title>
<style>body{background:#222831;color:#eee;font:16px/1.5 system-ui;margin:16px}a{color:#80caff}main{display:grid;grid-template-columns:340px 1fr;gap:20px}aside{max-height:85vh;overflow:auto}button{display:block;width:100%;text-align:left;background:#303946;color:white;padding:9px;margin:5px 0;border:1px solid #758193;border-radius:5px;cursor:pointer}.active{background:#245778}figure{align-self:start;position:relative;margin:0;max-height:85vh;width:max-content;max-width:100%}figure img{display:block;max-height:85vh;max-width:100%;width:auto}#overlay{position:absolute;inset:0;width:100%;height:100%}p{white-space:pre-wrap}#details{font-size:14px}aside button small{display:block;color:#cbd4de}</style>
<style>[hidden]{display:none!important}</style><a href="index.html">Retour aux photos</a><h1>SCENE</h1><p>Annotations et préannotations : l’état de chaque objet distingue brouillon, correction et relecture humaine. Cyan : pixels du masque. Orange : incertitude. La validation d’objets ne certifie pas l’inventaire complet de la photo.</p><main><aside><button id="none">Voir uniquement la photo</button><button id="previous" hidden>Voir avant correction</button><div id="objects"></div><p id="details"></p></aside><figure><img id="photo" src="SOURCE" alt="Photo source"><img id="overlay" alt="" hidden></figure></main>
<script>const layers=LAYERS,container=document.getElementById('objects'),overlay=document.getElementById('overlay'),details=document.getElementById('details'),previous=document.getElementById('previous');
let selected=null,showingPrevious=false;
function displaySelection(){
    overlay.src=showingPrevious?selected.previous_overlay:selected.overlay;overlay.hidden=false;
    previous.hidden=!selected.previous_overlay;previous.textContent=showingPrevious?'Voir la proposition actuelle':'Voir avant correction';
    details.textContent=selected.extent+'\\nOrigine du point de départ : '+selected.method+'\\nObjet : '+selected.object_id+'\\nÉtat actuel : '+selected.audit_label+'\\nAudit historique de la proposition : '+selected.audit_notes+'\\nConstat actuel : '+selected.post_notes+'\\nVersion affichée : '+(showingPrevious?'avant correction':'actuelle')+'\\nNotes de préparation initiale : '+selected.notes.join(' ; ');
}
for(const item of layers){
    const b=document.createElement('button');b.textContent=item.name;const s=document.createElement('small');
    s.textContent=item.category+' · '+item.status+' · '+item.audit_label;b.append(s);
    b.onclick=()=>{container.querySelectorAll('button').forEach(x=>x.classList.remove('active'));b.classList.add('active');selected=item;showingPrevious=false;displaySelection();history.replaceState(null,'','#'+item.object_id);};
    container.append(b);
    if(location.hash.slice(1)===item.object_id)b.click();
}
previous.onclick=()=>{if(selected?.previous_overlay){showingPrevious=!showingPrevious;displaySelection();}};
document.getElementById('none').onclick=()=>{overlay.hidden=true;details.textContent='';previous.hidden=true;};</script></html>'''
        page=page.replace('SCENE',html.escape(scene)).replace('SOURCE',data_url(Image.fromarray(rgb),'JPEG')).replace('LAYERS',encoded)
        (output/filename).write_text(page,encoding='utf-8')
        index.append((scene,filename,len(rows),case['split'],sum(human_review_confirmed(r) for r in rows)))
    body='<!doctype html><html lang="fr"><meta charset="utf-8"><title>Annotations demandées</title><style>body{background:#222831;color:#eee;font:18px/1.6 system-ui;margin:30px}a{color:#80caff}</style><h1>Galerie des annotations</h1><p>Les dernières révisions sont affichées avec leur état réel : préannotation IA, brouillon, correction ou objet relu humainement. Les masques non relus restent exclus des références ; une photo n’est exhaustive qu’après vérification séparée de son inventaire.</p><p>Pour corriger : ouvrir Start-B5-Corpus.cmd, choisir la photo puis l’objet existant. Le guide constituer-corpus-segmentation.md explique la relecture.</p><ul>'
    for scene,filename,count,split,reviewed in index:body+=f'<li><a href="{html.escape(filename)}">{html.escape(scene)}</a> — {count} masques dont {reviewed} relus, ensemble {split}</li>'
    (output/'index.html').write_text(body+'</ul></html>',encoding='utf-8')
    print('Gallery:',output/'index.html',len(index),'photos')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('catalog',type=Path);p.add_argument('annotations',type=Path);p.add_argument('output',type=Path)
    p.add_argument('--audit',type=Path)
    a=p.parse_args();run(a.catalog,a.annotations,a.output,a.audit)
