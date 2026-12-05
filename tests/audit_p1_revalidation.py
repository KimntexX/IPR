"""Revalidate the OpenCV exit on fixed RAWs and build local French review boards."""

import argparse
from contextlib import chdir
from datetime import datetime, timezone
import html
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image

from analysis.render import RenderServer, runtime_env
from audit_opencv_exit import SCENES, file_sha, metrics, render, write_panels


DOMAINS = {
    'tons': ('Tons', 'Les ombres, les hautes lumières et les transitions de tons te conviennent-elles ?'),
    'detail': ('Détail', 'Les textures, le grain et les contours te conviennent-ils ?'),
    'optique': ('Optique', 'Les lignes, les coins et les franges de couleur te conviennent-ils ?'),
    'geometrie': ('Géométrie', 'Le cadrage, les lignes et la position des masques te conviennent-ils ?'),
    'empilement': ('Empilement', 'La pile te convient-elle sur les détails, le bruit et les zones mobiles ?'),
    'panorama': ('Panorama', 'Les raccords, les bords et la projection te conviennent-ils ?'),
}
TONES = {'exposition': ('exposure', .75), 'contraste': ('contrast', 40), 'ombres': ('shadows', 50),
         'hautes-lumieres': ('highlights', -50), 'blancs': ('whites', 40), 'noirs': ('blacks', -40)}
CURVE = [[[0, 0], [.25, .20], [.65, .71], [1, 1]], [], [], []]
CASES = {
    'tons': {
        'neutre': {},
        **{label: {'feature': feature, 'value': value} for label, (feature, value) in TONES.items()},
        'courbe': {'toneCurves': CURVE},
    },
    'detail': {
        'texture': {'feature': 'texture', 'value': 50},
        'clarte': {'feature': 'clarity', 'value': 50},
        'voile': {'feature': 'dehaze', 'value': 50},
        'voile-et-courbe': {'feature': 'dehaze', 'value': 50, 'toneCurves': CURVE},
        'netteté': {'sharpening': {'amount': 60, 'radius': 1.5, 'masking': 35}},
        'bruit-luminance': {'denoise': {'luminance': 50, 'chrominance': 0}},
        'bruit-couleur': {'denoise': {'luminance': 0, 'chrominance': 50}},
    },
    'optique': {
        'correction-objectif': {'feature': 'lens-correction', 'value': 1},
        'aberrations-chromatiques': {'feature': 'chromatic-aberration', 'value': 1},
    },
    'geometrie': {
        'projection': {'geometry': {'rotation': 11, 'vertical': 12, 'horizontal': -8}},
        'recadrage': {'geometry': {'rotation': -8, 'vertical': -10, 'scale': 109,
                                   'crop': [.09, .08, .82, .84]}},
    },
}

# Reported as hypotheses unless a control or the earlier attribution isolates the mechanism.
CANDIDATE_CAUSES = {
    'tons': ['5b8bae9', '101bca3', '4ef8797', 'ff63496', '2b89b28'],
    'detail': ['3bbb85f', 'caa11dd', '63a533e', '8db9500', '3a5cf5d', 'f6a31b0', 'c7a72f0'],
    'optique': ['f2948c7', 'ff7a8d3', 'df93865', 'b6ffec3', 'e02365f', '2164828', '44331a4', '02a5404'],
    'geometrie': ['b47f9ca', '85200ac', '9079b88'],
}


PAGE_CSS = """
:root{color-scheme:dark;font:16px system-ui}
body{background:#1b2027;color:#e8edf2;margin:24px auto;padding:0 20px;max-width:1280px}
a{color:#abd7ff} button,select,input{font:inherit;padding:.45em}
.row{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(230px,100%),1fr));gap:12px}
section{padding:16px;margin:18px 0;border:1px solid #485565;border-radius:8px}
figure{margin:0}figcaption{margin-bottom:6px}img{width:100%;height:auto;display:block}
.answer{display:flex;flex-wrap:wrap;gap:12px;align-items:center;margin-top:14px}
textarea{display:block;width:100%;max-width:76ch;margin-top:12px}
textarea[hidden]{display:none}
"""

PAGE_JS = """
function answers() {
    const cases = Array.from(document.querySelectorAll('section[data-case]'), card => ({
        cas: card.dataset.case, reponse: card.querySelector('select').value,
        commentaire: card.querySelector('input').value.trim()
    }));
    return JSON.stringify({schema_version: 1, campagne: document.body.dataset.campaign,
        domaine: document.body.dataset.domain, export_utc: new Date().toISOString(), cas: cases}, null, 2);
}
document.querySelector('#copy').addEventListener('click', async () => {
    const field = document.querySelector('#answers');
    const status = document.querySelector('#status');
    field.value = answers();
    field.hidden = false;
    field.select();
    try {
        if (navigator.clipboard) {
            await navigator.clipboard.writeText(field.value);
        } else if (!document.execCommand('copy')) {
            throw new Error();
        }
        status.textContent = 'Réponses copiées.';
    } catch {
        field.focus();
        field.select();
        status.textContent = 'Le texte est sélectionné. Copie-le avec Ctrl+C.';
    }
});
document.querySelector('#download').addEventListener('click', () => {
    const url = URL.createObjectURL(new Blob([answers()], {type: 'application/json'}));
    const link = document.createElement('a');
    link.href = url;
    link.download = 'reponses-p1-' + document.body.dataset.domain + '.json';
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 30000);
    document.querySelector('#status').textContent = 'Téléchargement demandé. Regarde dans les téléchargements du navigateur.';
});
"""


def write_json(path, data):
    profile = dict(campaign_id=path.stem, analyzer_version=1, protocol='P1 O6 and issue #31', protocol_version=1)
    profile.update(data)
    with path.open('x', encoding='utf-8', newline='\n') as stream:
        json.dump(profile, stream, indent=2, ensure_ascii=False, allow_nan=False)
        stream.write('\n')


def write_board(output, domain, cards, campaign):
    title, question = DOMAINS[domain]
    blocks = []
    for key, label, description, pictures in cards:
        images = ''.join(
            f'<figure><figcaption>{html.escape(caption)}</figcaption>'
            f'<a href="{html.escape(name)}" target="_blank" rel="noopener">'
            f'<img src="{html.escape(name)}" alt="{html.escape(caption)}" loading="lazy"></a></figure>'
            for name, caption in pictures)
        blocks.append(
            f'<section data-case="{html.escape(key)}"><h2>{html.escape(label)}</h2>'
            f'<p>{html.escape(description)}</p><div class="row">{images}</div><div class="answer">'
            f'<label>{html.escape(question)} <select><option value="">Non renseigné</option>'
            '<option value="conforme">Oui</option><option value="ecart-genant">Écart gênant</option>'
            '<option value="non-juge">Impossible à juger</option></select></label>'
            '<label>Remarque <input type="text"></label></div></section>')
    (output / f'{domain}.html').write_text(
        f'<!doctype html><html lang="fr"><meta charset="utf-8"><title>{title} · IPR P1</title>'
        f'<style>{PAGE_CSS}</style><body data-domain="{domain}" data-campaign="{html.escape(campaign)}">'
        f'<p><a href="index.html">Toutes les planches</a></p><h1>{title}</h1>'
        '<p>La référence est v0.7.122-beta. Clique sur une image pour ouvrir le fichier à sa taille '
        'native. Le détail est un extrait à 100 %. Renseigne les cas que tu peux juger, puis '
        'copie les réponses ou télécharge leur fichier JSON avant de fermer la page.</p>'
        '<button id="copy" type="button">Copier les réponses</button> '
        '<button id="download" type="button">Télécharger les réponses (JSON)</button>'
        '<p id="status" role="status"></p><textarea id="answers" rows="8" readonly hidden '
        'aria-label="Réponses au format JSON"></textarea>'
        + ''.join(blocks) + f'<script>{PAGE_JS}</script></body></html>', encoding='utf-8')


def write_index(output):
    pages = [f'<li><a href="{domain}.html">{title}</a></li>'
             for domain, (title, _) in DOMAINS.items() if (output / f'{domain}.html').is_file()]
    (output / 'index.html').write_text(
        f'<!doctype html><html lang="fr"><meta charset="utf-8"><title>Revue P1 · IPR</title>'
        f'<style>{PAGE_CSS}</style><h1>Sortie d’OpenCV · contrôle photographique</h1>'
        '<p>Canon EOS 60D et EOS R6 Mark III. Les réponses se sauvegardent depuis chaque planche.</p>'
        f'<ul>{"".join(pages)}</ul></html>', encoding='utf-8')


def panels(output, key, before, after):
    assets = output / 'images'
    assets.mkdir(exist_ok=True)
    names = write_panels(assets, key, before, after)
    return [(f'images/{names[i]}', caption) for i, caption in (
        (0, 'Référence'), (2, 'Dev'), (1, 'Référence · détail'), (3, 'Dev · détail'),
        (4, 'Écart agrandi ×8'))]


def common_extent(before, after):
    height = min(before.shape[0], after.shape[0])
    width = min(before.shape[1], after.shape[1])
    return before[:height, :width], after[:height, :width]


def camera_profile(adobe_root, camera):
    model = f'Canon {camera}'
    files = sorted((adobe_root / 'CameraProfiles' / 'Camera' / model).glob('*Camera Neutral.dcp'))
    if len(files) != 1:
        raise ValueError(f'Expected exactly one installed Camera Neutral DCP for {camera}: {files}')
    return files[0]


def camera_server(tree, executable, manifest=None):
    with chdir(tree):
        os.environ['IPR_RAW_NORMALIZATION_MANIFEST'] = str(manifest or tree / 'config/raw-normalization.json')
        return RenderServer(executable)


def render_cases(args, results, boards):
    for name in args.scenes:
        camera = SCENES[name]
        source = args.base / name
        profile = camera_profile(args.adobe_root, camera)
        profile_id = dict(name=profile.name, sha256=file_sha(profile))
        with (camera_server(args.reference_tree, args.reference) as reference,
              camera_server(args.candidate_tree, args.candidate) as candidate):
            neutral = None
            for domain, cases in CASES.items():
                for label, recipe in cases.items():
                    row = dict(source=name, camera=camera, case=label, recipe=recipe, dcp=profile_id)
                    key = f'{source.stem}-{label}'
                    try:
                        before, row['reference'] = render(reference, source, recipe)
                        after, row['candidate'] = render(candidate, source, recipe)
                        for role in ('reference', 'candidate'):
                            if row[role]['dcp_profile'] != profile.stem:
                                raise ValueError(f"{role}: unexpected profile {row[role]['dcp_profile']}")
                        a, b = common_extent(before, after)
                        row['same_extent'] = before.shape == after.shape
                        row['comparison_extent'] = list(a.shape[:2])
                        if label == 'neutre':
                            neutral = (before, after) if row['same_extent'] else None
                        row['encoded_srgb16'] = metrics(a, b)
                        if neutral is not None and label != 'neutre' and a.shape == neutral[0].shape:
                            if domain in ('tons', 'detail'):
                                row['adjustment_delta'] = metrics(a, b, neutral)
                        if domain == 'optique':
                            fields = (('lens_geometry_applied', 'lens_vignetting_applied')
                                      if label == 'correction-objectif' else ('chromatic_aberration_applied',))
                            row['operation_applied_on_both'] = {
                                field: all(row[role][field] for role in ('reference', 'candidate')) for field in fields}
                        score = row['encoded_srgb16']
                        description = (f"Écart P50 / P95 / max : {score['p50_max_channel_dn16']} / "
                                       f"{score['p95_max_channel_dn16']} / {score['max_dn16']} sur 65 535.")
                        if not row['same_extent']:
                            description += ' Cadres différents. Mesure sur leur intersection aux mêmes coordonnées.'
                        if domain == 'optique' and not all(row['operation_applied_on_both'].values()):
                            description += ' Une correction demandée manque dans au moins un rendu.'
                        images = panels(args.output, key, a, b)
                        del before, after, a, b
                        boards[domain].append((key, f'{source.stem} · {label}', description, images))
                    except ValueError as exc:
                        row['error'] = str(exc).replace(str(source), name)
                    results[domain].append(row)
                    print(name, label, row.get('encoded_srgb16', {}).get('p95_max_channel_dn16'),
                          row.get('error', ''), flush=True)


def measure_effect(plain, masked, plain_export, masked_export):
    a = np.asarray(plain, dtype=np.int16)
    b = np.asarray(masked, dtype=np.int16)
    c = np.asarray(plain_export, dtype=np.int16)
    d = np.asarray(masked_export, dtype=np.int16)
    valid = (a[:, :, 3] == 255) & (b[:, :, 3] == 255) & (c[:, :, 3] == 255) & (d[:, :, 3] == 255)
    preview = np.max(np.abs(b[:, :, :3] - a[:, :, :3]), axis=2)
    export = np.max(np.abs(d[:, :, :3] - c[:, :, :3]), axis=2)
    band = np.abs(preview[valid] - export[valid])
    levels = []
    for level in (2, 4, 8):
        on_preview = (preview >= level) & valid
        on_export = (export >= level) & valid
        union = int((on_preview | on_export).sum())
        centers = [np.mean(np.argwhere(mask), axis=0) for mask in (on_preview, on_export) if mask.any()]
        levels.append(dict(threshold_dn8=level, preview_pixels=int(on_preview.sum()),
                           export_pixels=int(on_export.sum()),
                           intersection_over_union=float((on_preview & on_export).sum() / union) if union else None,
                           centroid_gap_preview_px=float(np.linalg.norm(centers[0] - centers[1]))
                           if len(centers) == 2 else None))
    return dict(opaque_pixels=int(valid.sum()), effect_difference_dn8=dict(
        p50=float(np.quantile(band, .50)), p95=float(np.quantile(band, .95)), max=int(band.max())),
        supports=levels)


def geometry_application(args, cards):
    if not args.editor_geometry:
        return []
    results = []
    executable = args.editor_geometry
    with TemporaryDirectory(prefix='p1-geometry-') as name:
        temp = Path(name)
        for source_name in args.scenes:
            src = args.base / source_name
            rendered = temp / src.stem
            env = runtime_env(executable)
            env['IPR_RAW_NORMALIZATION_MANIFEST'] = str(args.candidate_tree / 'config/raw-normalization.json')
            completed = subprocess.run(
                [str(executable), '--photo-audit', str(src), str(rendered)], cwd=args.candidate_tree,
                env=env, capture_output=True, timeout=600)
            if completed.returncode:
                results.append(dict(source=source_name, error=f'editorGeometryTests exit {completed.returncode}',
                                    diagnostic=completed.stderr.decode(errors='replace')[-600:].replace(str(temp), '<scratch>')))
                continue
            report = json.loads((rendered / 'geometry.json').read_text(encoding='utf-8'))
            preview = [Image.open(rendered / f'{state}-preview.png').convert('RGBA') for state in ('plain', 'masked')]
            exports = [Image.open(rendered / f'{state}.png').convert('RGBA').resize(
                preview[0].size, Image.Resampling.BOX) for state in ('plain', 'masked')]
            report['effect'] = measure_effect(*preview, *exports)
            report['sha256'] = file_sha(src)
            results.append(report)
            assets = args.output / 'images'
            pics = []
            for i, (image, label) in enumerate(zip(
                    [preview[0], exports[0], preview[1], exports[1]],
                    ('Aperçu sans masque', 'Export sans masque, réduit', 'Aperçu avec masque', 'Export avec masque, réduit'))):
                filename = f'{src.stem}-application-{i}.png'
                image.save(assets / filename)
                pics.append((f'images/{filename}', label))
            cards.append((f'{src.stem}-application', f'{src.stem} · aperçu et export de dev',
                          'Rotation 11°, perspective verticale 12, recadrage et masque radial à +0,7 EV. '
                          'La différence de rendu autour du seuil varie avec le détail de la photo.', pics))
            print(source_name, 'aperçu/export', report['plain'], flush=True)
    return results


def warp_oracle(args):
    if not args.image_warp:
        return None
    completed = subprocess.run([str(args.image_warp)], cwd=args.candidate_tree,
                               capture_output=True, text=True, timeout=120)
    observations = []
    for match in re.finditer(r'^projective (\w+) (\S+) (\S+)$', completed.stdout, re.MULTILINE):
        name, warp, remap = match.groups()
        observations.append(dict(kernel=name, warping_max_abs=float(warp), remapping_max_abs=float(remap)))
    return dict(executable_sha256=file_sha(args.image_warp), tolerance_abs=1e-5,
                output=observations, return_code=completed.returncode, stderr=completed.stderr.strip())


def main(args):
    args.output.mkdir(parents=True, exist_ok=True)
    args.evidence.mkdir(parents=True, exist_ok=True)
    os.environ['IPR_ADOBE_CAMERARAW_DIR'] = str(args.adobe_root)
    os.environ['QT_QPA_PLATFORM'] = 'offscreen'
    start = datetime.now(timezone.utc)
    stamp = start.strftime('%Y%m%dT%H%M%SZ')
    results = {domain: [] for domain in CASES}
    boards = {domain: [] for domain in CASES}
    render_cases(args, results, boards)
    geometry = geometry_application(args, boards['geometrie'])
    warp = warp_oracle(args)
    common = dict(
        schema_version=1, data_version=1, measured_at_utc=start.isoformat(), campaign=args.output.name,
        analyzer='tests/audit_p1_revalidation.py', environment=args.environment,
        reference=dict(commit=args.reference_commit, tag='v0.7.122-beta', libraw=args.reference_libraw,
                       executable_sha256=file_sha(args.reference),
                       raw_manifest_sha256=file_sha(args.reference_tree / 'config/raw-normalization.json')),
        candidate=dict(commit=args.candidate_commit, dev_base='1dcc35b', libraw=args.candidate_libraw,
                       executable_sha256=file_sha(args.candidate),
                       raw_manifest_sha256=file_sha(args.candidate_tree / 'config/raw-normalization.json')),
        prior_attribution='p1-attribution-v001-20261129T204159Z.json',
        metric='Absolute max RGB channel difference in encoded sRGB DN16 on the common top-left extent.',
        limits=['P50/P95/max are screening measures, with no perceptual threshold.',
                'The adjustment delta subtracts the neutral difference at the same coordinates. '
                'It cannot by itself isolate a change in the adjustment algorithm.'])
    for domain in CASES:
        extra = {}
        if domain == 'geometrie':
            extra = dict(application=geometry, analytical_warp=warp,
                         application_tool_sha256=file_sha(args.editor_geometry) if args.editor_geometry else None)
        write_json(args.evidence / f'p1-o6-{domain}-v001-{stamp}.json',
                   dict(common, domain=domain, possible_contributing_commits=CANDIDATE_CAUSES[domain],
                        results=results[domain], **extra))
        write_board(args.output, domain, boards[domain], args.output.name)
    write_index(args.output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('reference', 'candidate', 'reference-tree', 'candidate-tree', 'base', 'output', 'adobe-root', 'evidence'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=True)
    for name in ('reference-commit', 'candidate-commit', 'environment', 'reference-libraw', 'candidate-libraw'):
        parser.add_argument('--' + name, required=True)
    for name in ('editor-geometry', 'image-warp'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve())
    parser.add_argument('--scenes', nargs='+', choices=SCENES, default=list(SCENES))
    main(parser.parse_args())
