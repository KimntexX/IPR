"""Local human-reviewed training corpus. No training, model loading or downloads."""
import argparse
import datetime
import hashlib
import io
import json
from pathlib import Path
import uuid

import numpy as np
from PIL import Image

from click_segmentation import sha256, write_json
from local_bench_http import create_server, console_log
from segmentation_annotation import Store, UI, rasterize


CATEGORIES = {
    'unclassified': 'Zone sans catégorie (segmentation seulement)',
    'person': 'Personne', 'animal': 'Animal', 'building': 'Bâtiment',
    'sky': 'Ciel', 'water': 'Eau', 'vegetation': 'Végétation',
    'ground': 'Sol', 'other': 'Autre objet',
    'dog': 'Chien', 'sea': 'Mer', 'tree': 'Arbre', 'flower': 'Fleur', 'rock': 'Rocher / roche',
    'climbing_hold': 'Prise ou volume d’escalade', 'climbing_wall': 'Mur d’escalade avec prises',
    'mat': 'Tapis / crash-pad',
}
CATEGORY_PARENT = {'dog': 'animal', 'sea': 'water', 'tree': 'vegetation', 'flower': 'vegetation'}
SPLITS = {'train', 'validation', 'test'}


def check_assignment(case, rows):
    if any(row['split'] != case['split'] or row.get('leakage_group') != case['leakage_group'] for row in rows):
        raise ValueError('La répartition du catalogue a changé après annotation : ne pas déplacer les objets')


def make_catalog(source, exposed_manifest):
    """Keep prior reserve untouched; exposed sessions can only become training."""
    data = json.loads(source.read_text(encoding='utf-8'))
    exposed = {c['session'] for c in json.loads(exposed_manifest.read_text(encoding='utf-8'))['cases']}
    result = []
    groups = {}
    for case in data['cases']:
        row = dict(case)
        group = row.get('leakage_group') or row.get('session')
        if not group: raise ValueError('Chaque photo demande une séance / un groupe de fuite')
        if group in exposed or row.get('session') in exposed:
            if row.get('split') == 'reserve': raise ValueError('Réserve déjà exposée : répartition à revoir')
            split = 'train'
        elif row.get('split') == 'reserve':
            split = 'test'
        else:
            split = 'validation' if int(hashlib.sha256(('b5-corpus-v1|'+group).encode()).hexdigest()[:8], 16) % 5 == 0 else 'train'
        if group in groups and groups[group] != split: raise ValueError('Groupe réparti entre plusieurs ensembles')
        groups[group] = split
        row.update(image=str((source.parent / row['image']).resolve()), split=split, leakage_group=group)
        result.append(row)
    return {'schema_version': 1, 'campaign': 'b5-training-corpus',
        'policy': 'Session groups locked before training; exposed sessions train only; old reserve test only.',
        'manual_group_review_required': True, 'origin_sha256': sha256(source),
        'exposed_manifest_sha256': sha256(exposed_manifest), 'groups': groups, 'cases': result}


def metadata(payload, case, mask, seed):
    category = payload.get('category', 'unclassified')
    status = payload.get('status', 'draft')
    if category not in CATEGORIES or status not in {'draft', 'preannotated_ai', 'corrected', 'reviewed'}:
        raise ValueError('Catégorie ou état invalide')
    extent = str(payload.get('extent', '')).strip()
    reviewer = str(payload.get('reviewer', '')).strip()
    if len(extent) > 500 or len(reviewer) > 100: raise ValueError('Texte trop long')
    if status not in {'draft', 'preannotated_ai'} and (not payload.get('completed') or not extent):
        raise ValueError('Décrire la zone et vérifier le contour avant de le déclarer corrigé')
    if status == 'reviewed' and (payload.get('human_verified') is not True or not reviewer):
        raise ValueError('La relecture humaine et son auteur sont obligatoires')
    array = np.array(mask)
    yy, xx = np.where(array == 255)
    bbox = [int(xx.min()), int(yy.min()), int(xx.max())+1, int(yy.max())+1] if len(xx) else None
    return {'corpus_schema_version': 1, 'category': category, 'extent': extent,
        'status': status, 'human_verified': status == 'reviewed',
        'category_parent': CATEGORY_PARENT.get(category),
        'reviewer': reviewer if status == 'reviewed' else None,
        'independent_review': False, 'bbox_xyxy_exclusive': bbox,
        'leakage_group': case['leakage_group'], 'seed': seed,
        'origin': 'model proposal with manual review status recorded separately' if seed else 'manual annotation',
        'segmentation_eligible': status == 'reviewed',
        'semantic_label_known': category != 'unclassified',
        'corpus_tool_sha256': sha256(__file__)}


class CorpusStore(Store):
    def __init__(self, catalog, output, reviews):
        # Never mix this workflow with existing manual references or model trials.
        self.reviews_path = Path(reviews).resolve()
        self.output_path = Path(output).resolve()
        if self.output_path.is_relative_to(self.reviews_path) or self.reviews_path.is_relative_to(self.output_path):
            raise ValueError('Corpus et essais doivent être dans des dossiers distincts')
        super().__init__(catalog, output)
        self.proposals = {}
        groups = {}
        capture_splits = {}
        for case in self.cases.values():
            group = case.get('leakage_group')
            if not group or case.get('split') not in SPLITS: raise ValueError('Catalogue de corpus requis')
            if group in groups and groups[group] != case['split']: raise ValueError('Fuite entre ensembles')
            groups[group] = case['split']
            capture = case.get('capture_id', case['id'])
            if capture in capture_splits and capture_splits[capture] != case['split']:
                raise ValueError('Deux rendus de la même prise sont dans des ensembles différents')
            capture_splits[capture] = case['split']
        self.refresh_proposals()

    def refresh_proposals(self):
        # Include immutable local copies, so existing revisions survive disconnection.
        self.proposals = {}
        for path in [*self.reviews_path.rglob('review.json'), *self.output.glob('seed-assets/*/review.json')]:
            row = json.loads(path.read_text(encoding='utf-8'))
            self.proposals[path.parent.name] = (path, row)

    def proposals_for(self, case_id):
        case = self.cases[case_id]
        if case['split'] == 'test' or (case.get('manual_only') and not case.get('vision_assistance_allowed')): return []
        self.refresh_proposals()
        digest = sha256(case['image'])
        return [{'id': key, 'created_utc': row['created_utc'], 'old_label': row.get('target'),
                 'description': self.proposal_description(case, row)}
                for key, (_, row) in self.proposals.items() if row['source_sha256'] == digest
                and (not self.is_training_proposal(row) or self.is_native_training_proposal(case, row))
                and (not case.get('manual_only') or self.is_visual_proposal(row))]

    def proposal_description(self, case, record):
        if self.is_native_training_proposal(case, record):
            return 'Brouillon de détourage — à relire'
        if self.is_visual_proposal(record):
            if record['ai_preparation'].get('refinement'):
                return 'Reprise visuelle Codex — à relire'
            return 'Préannotation visuelle Codex — à relire'
        return 'Proposition SAM — intention à redéfinir'

    @staticmethod
    def is_visual_proposal(record):
        return record.get('ai_preparation', {}).get('method') == 'codex_visual_native_v001'

    @staticmethod
    def is_training_proposal(record):
        return record.get('ai_preparation', {}).get('method') == 'ipr_guided_training_native_v001'

    def is_native_training_proposal(self, case, record):
        return (case['split'] == 'train' and case.get('native_training_assistance_allowed') is True
                and self.is_training_proposal(record))

    def seed(self, case_id, seed_id, retain=False):
        case = self.cases[case_id]
        if case['split'] == 'test': raise ValueError('Aucune proposition modèle sur le test réservé')
        if case.get('manual_only') and not case.get('vision_assistance_allowed'):
            raise ValueError('Aucune proposition modèle sur ce lot de validation manuel')
        path, record = self.proposals[seed_id]
        visual = self.is_visual_proposal(record)
        if self.is_training_proposal(record) and not self.is_native_training_proposal(case, record):
            raise ValueError('Ce brouillon est réservé au lot d’apprentissage autorisé')
        native = visual or self.is_native_training_proposal(case, record)
        if case.get('manual_only') and not visual:
            raise ValueError('Ce lot assisté refuse les propositions du modèle SAM évalué')
        if record['source_sha256'] != sha256(case['image']): raise ValueError('Proposition d’une autre photo')
        prediction = path.parent / 'prediction-analysis.png'
        if sha256(prediction) != record['prediction_sha256']: raise ValueError('Proposition modifiée')
        with Image.open(prediction) as image:
            if image.mode != 'L': raise ValueError('Proposition attendue en niveaux de gris')
            if list(image.size) != record['analysis_size']: raise ValueError('Dimensions de proposition invalides')
            if not np.isin(np.array(image), [0, 128, 255] if native else [0, 255]).all(): raise ValueError('Étiquettes de proposition invalides')
            if native:
                if image.size != self.source_size(case): raise ValueError('Préannotation visuelle non native')
                mask = image.convert('L').copy()
            else:
                mask = image.convert('L').resize(self.source_size(case), Image.Resampling.NEAREST)
        if retain:
            folder = self.output/'seed-assets'/seed_id
            saved_record = folder/'review.json'
            if not saved_record.exists():
                folder.mkdir(parents=True, exist_ok=True)
                with (folder/'prediction-analysis.png').open('xb') as stream:
                    stream.write(prediction.read_bytes())
                with saved_record.open('xb') as stream:
                    stream.write(path.read_bytes())
            elif sha256(folder/'prediction-analysis.png') != record['prediction_sha256']:
                raise ValueError('La copie de provenance a changé')
            self.proposals[seed_id] = (saved_record, record)
        provenance = {'review_id': seed_id, 'review_sha256': sha256(path),
            'prediction_sha256': record['prediction_sha256'], 'model_sha256': record['model_sha256'],
            'seed_analysis_size': record['analysis_size'], 'upsampled_not_full_resolution_truth': not native}
        if record.get('ai_preparation'): provenance['ai_preparation'] = record['ai_preparation']
        return mask, provenance

    def render_mask(self, payload, size):
        initial = self.seed(payload['case_id'], payload['seed_id'])[0] if payload.get('seed_id') else None
        return rasterize(size, payload['entries'], initial)

    def annotation_metadata(self, payload, case, mask):
        seed = self.seed(case['id'], payload['seed_id'], retain=True)[1] if payload.get('seed_id') else None
        result = metadata(payload, case, mask, seed)
        previous = next((r for r in self.revisions(case['id']) if r['object_id'] == payload.get('object_id')), None)
        reference = previous.get('manual_reference') if previous else payload.get('_manual_import')
        if reference: result['manual_reference'] = reference
        preparation = (seed or {}).get('ai_preparation') or (previous or {}).get('ai_preparation')
        if preparation:
            result['origin'] = 'AI preannotation; human correction and review recorded separately'
            result['ai_preparation'] = preparation
            result['ai_assisted_reference'] = True
        return result

    def save(self, payload):
        # All revised masks go through a fresh explicit human confirmation.
        check_assignment(self.cases[payload['case_id']], self.revisions(payload['case_id']))
        return super().save({**payload, 'completed': payload.get('status') in {'corrected', 'reviewed'}})

    def photo_review(self, case_id, payload):
        rows = self.revisions(case_id)
        check_assignment(self.cases[case_id], rows)
        accepted = {r['object_id']: r for r in rows if r.get('status') == 'reviewed'}
        exhaustive = payload.get('exhaustive_categories', [])
        subjects = payload.get('main_subject_ids', [])
        if not isinstance(exhaustive, list) or not set(exhaustive) <= (set(CATEGORIES) - {'unclassified', 'other'}):
            raise ValueError('Catégories exhaustives invalides')
        if not isinstance(subjects, list) or not set(subjects) <= set(accepted): raise ValueError('Sujet non relu')
        if payload.get('confirmed') is not True or not str(payload.get('reviewer', '')).strip():
            raise ValueError('Confirmez la revue de toute la photo et indiquez votre nom')
        if any((r.get('category') in exhaustive or CATEGORY_PARENT.get(r.get('category')) in exhaustive)
               and r.get('status') != 'reviewed' for r in rows):
            raise ValueError('Une catégorie dite exhaustive contient encore un objet non relu')
        # No class is implied absent: only explicitly checked classes are exhaustive.
        record = {'schema_version': 1, 'created_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
            'case_id': case_id, 'reviewer': payload['reviewer'], 'exhaustive_categories': sorted(set(exhaustive)),
            'main_subject_ids': sorted(set(subjects)), 'source_sha256': sha256(self.cases[case_id]['image']),
            'annotation_snapshot': {r['object_id']: r['truth_sha256']+'|'+str(r['revision']) for r in rows}}
        folder = self.output/'photo-reviews'; folder.mkdir(exist_ok=True)
        write_json(folder/(uuid.uuid4().hex+'.json'), record)
        return record

    def latest_photo_review(self, case_id, rows):
        reviews = []
        for path in (self.output/'photo-reviews').glob('*.json'):
            row = json.loads(path.read_text(encoding='utf-8'))
            if row['case_id'] == case_id: reviews.append(row)
        if not reviews: return None
        latest = max(reviews, key=lambda r: r['created_utc'])
        snapshot = {r['object_id']: r['truth_sha256']+'|'+str(r['revision']) for r in rows}
        return latest if latest['annotation_snapshot'] == snapshot else None

    def corpus_export(self):
        objects, photos = [], []
        seen_sources = {}
        for case_id, case in self.cases.items():
            rows = self.revisions(case_id)
            check_assignment(case, rows)
            photo = self.latest_photo_review(case_id, rows)
            if not rows and photo is None: continue
            digest = sha256(case['image'])
            if digest in seen_sources and seen_sources[digest] != case['split']:
                raise ValueError('Même photo dans plusieurs ensembles')
            seen_sources[digest] = case['split']
            if photo and photo['source_sha256'] != digest: raise ValueError('La photo inventoriée a changé')
            complete = photo['exhaustive_categories'] if photo else []
            accepted = []
            for row in rows:
                if digest != row['source_sha256'] or sha256(row['truth']) != row['truth_sha256']:
                    raise ValueError('Source ou masque modifié : export refusé')
                if row.get('status') != 'reviewed': continue
                if not row.get('human_verified') or not row.get('reviewer'): raise ValueError('Relecture absente')
                entry = {key: row[key] for key in ('object_id', 'revision', 'category', 'name', 'extent',
                    'truth', 'truth_sha256', 'source_sha256', 'oriented_size', 'bbox_xyxy_exclusive',
                    'mask_pixels', 'seed', 'reviewer', 'points', 'labels')}
                if row.get('manual_reference'): entry['manual_reference'] = row['manual_reference']
                for key in ('ai_preparation', 'ai_assisted_reference', 'independent_review'):
                    if key in row: entry[key] = row[key]
                entry.update(image=case['image'], case_id=case_id, split=case['split'],
                    capture_id=case.get('capture_id',case_id), alternative_render_of=case.get('alternative_render_of'),
                    leakage_group=case['leakage_group'], camera=case.get('camera'),
                    category_parent=CATEGORY_PARENT.get(row['category']),
                    detection_eligible=row['category'] in complete or CATEGORY_PARENT.get(row['category']) in complete)
                objects.append(entry); accepted.append(row['object_id'])
            photos.append({'case_id': case_id, 'image': case['image'], 'source_sha256': digest,
                'source_size': list(self.source_size(case)), 'camera': case.get('camera'),
                'split': case['split'], 'leakage_group': case['leakage_group'],
                'exhaustive_categories': complete, 'photo_review_current': photo is not None,
                'reviewed_object_ids': accepted, 'main_subject_ids': photo['main_subject_ids'] if photo else [],
                'background_definition': 'Complement of the union of designated subjects; uncertain pixels excluded. Not a semantic class.'})
        if not objects and not any(p['exhaustive_categories'] for p in photos):
            raise ValueError('Aucun masque relu ni absence de catégorie vérifiée à exporter')
        stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
        path = self.output/f'corpus-reviewed-v001-{stamp}.json'
        write_json(path, {'schema_version': 1, 'created_utc': stamp, 'catalog_sha256': sha256(self.catalog_path),
            'tool_sha256': sha256(__file__), 'coordinate_system': 'EXIF-oriented original pixels; bbox xyxy end exclusive; clicks normalized',
            'mask_labels': {'0': 'outside this object, not automatically a semantic negative', '128': 'unknown/exclude from loss', '255': 'object'},
            'split_policy': 'Group-locked, no random object split; human near-duplicate/group audit still required',
            'qualification': 'Prepared annotations; not an automatically qualified training bench',
            'objects': objects, 'photos': photos})
        return path

    def coverage(self):
        counts = {split: {'photos_available': 0, 'captures_available': set(), 'photos_annotated': 0,
                         'groups': set(), 'reviewed_masks': 0, 'ai_pending_masks': 0,
                         'categories': {}, 'category_photos': {}, 'difficulties': {}}
                  for split in SPLITS}
        for key, case in self.cases.items():
            counts[case['split']]['photos_available'] += 1
            counts[case['split']]['captures_available'].add(case.get('capture_id',key))
            rows = self.revisions(key)
            if not rows: continue
            count = counts[case['split']];count['photos_annotated'] += 1;count['groups'].add(case['leakage_group'])
            photo_categories = set()
            for row in rows:
                if row.get('status') == 'preannotated_ai': count['ai_pending_masks'] += 1
                if row.get('status') == 'reviewed':
                    count['reviewed_masks'] += 1
                    cat = row['category'];count['categories'][cat] = count['categories'].get(cat, 0)+1
                    photo_categories.add(cat)
                    difficulty = row.get('difficulty', 'non-classee')
                    count['difficulties'][difficulty] = count['difficulties'].get(difficulty, 0)+1
            for cat in photo_categories: count['category_photos'][cat] = count['category_photos'].get(cat, 0)+1
        for count in counts.values():
            count['groups'] = len(count['groups']);count['captures_available'] = len(count['captures_available'])
        return {'counts': counts, 'targets_are_planning_estimates': True,
            'pilot_target': {'distinct_photos': 120, 'reviewed_masks': 240, 'groups': 24},
            'not_a_qualification': True}


def server_for(store, port=0):
    def get_api(path, query):
        key = query.get('id', [''])[0]
        if path == '/api/catalog': return {'cases': store.describe(), 'output': str(store.output), 'mode': 'corpus', 'categories': CATEGORIES}
        if path == '/api/revisions': return store.revisions(key)
        if path == '/api/proposals': return store.proposals_for(key)
        if path == '/api/coverage': return store.coverage()
        if path == '/api/image':
            encoded, _, digest = store.image(key)
            return encoded, 'image/png', {'X-IPR-Source-Sha256': digest}
        if path == '/api/seed':
            mask, _ = store.seed(key, query['seed'][0])
            # Match manual overlay colors; transparent outside the seeded object.
            array = np.array(mask)
            rgba = np.zeros((*array.shape, 4), np.uint8);rgba[array == 255] = [57, 217, 144, 255]
            rgba[array == 128] = [245, 164, 54, 210]
            with io.BytesIO() as stream:
                Image.fromarray(rgba).save(stream, format='PNG'); encoded = stream.getvalue()
            return encoded, 'image/png', {}
        return None
    def post_api(path, payload):
        if path == '/api/save': return store.save({k: v for k, v in payload.items() if k != '_manual_import'})
        if path == '/api/corpus-export': return {'path': str(store.corpus_export())}
        if path == '/api/photo-review': return store.photo_review(payload['case_id'], payload)
        return None
    return create_server(UI, get_api, post_api, port)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('catalog', type=Path);parser.add_argument('output', type=Path)
    parser.add_argument('--reviews', type=Path, required=True)
    parser.add_argument('--port', type=int, default=0);parser.add_argument('--ready-file', type=Path)
    parser.add_argument('--log-file', type=Path)
    args = parser.parse_args()
    with console_log(args.log_file):
        store = CorpusStore(args.catalog, args.output, args.reviews)
        server, token = server_for(store, args.port)
        import os
        url = f'http://127.0.0.1:{server.server_port}/#token={token}'
        try:
            if args.ready_file: write_json(args.ready_file, {'url': url, 'pid': os.getpid(), 'output': str(store.output)})
            print(url, flush=True);server.serve_forever()
        except KeyboardInterrupt: pass
        finally: server.server_close()


if __name__ == '__main__': main()
