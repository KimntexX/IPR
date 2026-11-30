"""Render a private, read-only audit index linked to the current mask gallery."""
import argparse
from collections import Counter
import html
import json
import os
from pathlib import Path


LABELS = {'needs_refinement': 'Défaut à reprendre',
          'needs_boundary_review': 'Bords à reprendre',
          'plausible_draft': 'Globalement plausible, à relire',
          'dependency_review': 'Exclusions à reprendre',
          'scope_review': 'Périmètre à confirmer'}


def run(audit, annotations, gallery, output):
    data = json.loads(audit.read_text(encoding='utf-8'));latest = {}
    for path in annotations.glob('*/annotation.json'):
        row = json.loads(path.read_text(encoding='utf-8'));key = row['object_id']
        if key not in latest or row['revision'] > latest[key]['revision']:latest[key] = row
    counts = Counter(row['visual_review']['status'] for row in data['objects'])
    revised = sum(latest[row['object_id']]['truth_sha256'] != row['mask_sha256'] for row in data['objects'])
    output.mkdir(parents=True, exist_ok=True)
    parts = ['''<!doctype html><html lang="fr"><meta charset="utf-8"><title>Audit des masques B5</title>
<style>body{background:#222831;color:#eee;font:16px/1.5 system-ui;margin:24px}a{color:#80caff}table{border-collapse:collapse;width:100%}td,th{padding:10px;border-bottom:1px solid #55616d;text-align:left;vertical-align:top}input{padding:10px;width:min(600px,90%);margin:15px 0}small{display:block;color:#cbd4de}.revised{color:#ffde80}img{max-width:100%;height:auto}summary{cursor:pointer}h2{margin-top:35px}</style>
<h1>Audit des 275 préannotations</h1><p>Relecture par Codex, sans validation humaine indépendante.
Les constats ci-dessous portent sur les versions initiales. « Globalement plausible » ne certifie ni les pixels ni l'exhaustivité.
Les 471 RAW hors de ce lot restent non annotés.</p><h2>Bilan initial</h2><ul>''']
    for status, count in counts.items():parts.append(f'<li>{html.escape(LABELS[status])} : {count}</li>')
    parts.append(f'''</ul><p>{revised} objets ont une proposition révisée après audit : ce nombre ne signifie pas qu'ils sont validés.
Dans la galerie, sélectionner un objet puis utiliser « Voir avant correction » pour comparer.
Les défauts fins restant dans les personnes et les silhouettes sombres sont explicitement à relire.</p>
<h2>Contrôle conseillé</h2><p>Commencer par 9549 / Mur visible avec prises ; 9425 / Prise 02 et Prise 03 ;
9433 / Prise 10 ; 9616 / Prise 06 et Prise 11 ; puis les deux personnes de 0295 et la personne accroupie de 0283.
Le prototype de corpus permet ensuite de corriger et d'enregistrer une véritable relecture humaine.</p>
<input id="search" aria-label="Filtrer les constats" placeholder="Photo, objet ou défaut…">
<table><thead><tr><th>Photo / objet</th><th>Constat initial</th><th>Observation</th></tr></thead><tbody>''')
    for row in data['objects']:
        review = row['visual_review'];changed = latest[row['object_id']]['truth_sha256'] != row['mask_sha256']
        link = os.path.relpath(gallery/(row['scene']+'.html'),output).replace('\\','/')+'#'+row['object_id']
        parts.append('<tr><td><a href="'+html.escape(link)+'">'+html.escape(row['scene']+' / '+row['name'])+
                     '</a><small>'+html.escape(row['category'])+'</small></td><td>'+html.escape(LABELS[review['status']])+
                     ('<small class="revised">Proposition révisée à contrôler</small>' if changed else '')+
                     '</td><td>'+html.escape(review['notes'])+'</td></tr>')
    parts.append('''</tbody></table><h2>Planches de l'audit initial</h2><p>Source à gauche, masque initial à droite pour chaque objet.
Ces planches conservent les défauts d'origine ; la galerie liée plus haut affiche la dernière proposition.</p>''')
    for page in range(1, data['inspection_pages']+1):
        name=f'audit-{page:02d}.png'
        parts.append(f'<details><summary>Planche {page}</summary><a href="{name}"><img loading="lazy" src="{name}" alt="Planche {page}"></a></details>')
    parts.append('''<script>document.getElementById('search').oninput=(event)=>{
const value=event.target.value.toLocaleLowerCase();document.querySelectorAll('tbody tr').forEach(row=>{row.hidden=!row.textContent.toLocaleLowerCase().includes(value);});};</script></html>''')
    (output/'index.html').write_text(''.join(parts),encoding='utf-8')
    print('Private audit index:',len(data['objects']),'objects,',revised,'revised proposals')


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ['audit','annotations','gallery','output']:parser.add_argument(name,type=Path)
    args=parser.parse_args();run(args.audit,args.annotations,args.gallery,args.output)
