"""Optional Edge workflow: proposal -> manual correction -> human review -> export."""
import argparse
import json
from pathlib import Path
import threading

from playwright.sync_api import sync_playwright, expect

from segmentation_training_corpus import server_for
from test_segmentation_corpus import fixture


def run(edge, screenshot):
    with fixture() as (root, source, store):
        before = source.read_bytes()
        seed = root/'trials'/('a'*32)/'prediction-analysis.png';seed_before = seed.read_bytes()
        server, token = server_for(store)
        thread = threading.Thread(target=lambda: server.serve_forever(poll_interval=.02))
        thread.start();errors = []
        try:
            with sync_playwright() as playwright:
                browser = playwright.chromium.launch(executable_path=str(edge), headless=True)
                try:
                    page = browser.new_page(viewport={'width': 1500, 'height': 1100})
                    page.on('pageerror', lambda e: errors.append(str(e)))
                    page.goto(f'http://127.0.0.1:{server.server_port}/#token={token}')
                    expect(page.locator('#corpusIntent')).to_be_visible()
                    expect(page.locator('#export')).to_be_hidden()
                    page.select_option('#caseSelect', 'photo-1')
                    expect(page.locator('#status')).to_contain_text('Photo prête')
                    expect(page.locator('#seedSelect option')).to_have_count(2)
                    # A verified negative photo must not require a fake empty object.
                    page.fill('#reviewer', 'test reviewer')
                    page.locator('#exhaustiveClasses input[value="animal"]').check()
                    page.check('#photoConfirmed');page.click('#savePhotoReview')
                    expect(page.locator('#status')).to_contain_text('Inventaire de la photo enregistré')
                    page.click('#corpusExport');expect(page.locator('#status')).to_contain_text('Corpus relu exporté')
                    assert store.revisions('photo-1') == []
                    page.select_option('#seedSelect', 'a'*32);page.click('#importSeed')
                    expect(page.locator('#status')).to_contain_text('Nouvel objet en brouillon')
                    page.fill('#name', 'personne de gauche')
                    page.fill('#extent', 'toute la personne visible, sans son voisin')
                    page.select_option('#category', 'person')
                    box = page.locator('#overlay').bounding_box()
                    page.click('[data-tool="positive"]')
                    page.mouse.click(box['x']+.5*box['width'], box['y']+.5*box['height'])
                    page.check('#completed');page.select_option('#corpusStatus', 'corrected');page.click('#save')
                    expect(page.locator('#status')).to_contain_text('État : corrected')
                    page.click('#corpusExport')
                    expect(page.locator('#status')).to_contain_text('Aucun masque relu')
                    page.uncheck('#completed');page.select_option('#corpusStatus', 'preannotated_ai')
                    page.click('#save');expect(page.locator('#status')).to_contain_text('État : preannotated_ai')
                    ai=store.revisions('photo-1')[0]
                    assert not ai['completed'] and not ai['human_verified'] and ai['reviewer'] is None
                    page.click('#refreshCoverage');expect(page.locator('#coverage')).to_contain_text('IA à relire')
                    page.click('#corpusExport');expect(page.locator('#status')).to_contain_text('Aucun masque relu')
                    page.check('#completed')
                    page.fill('#reviewer', 'test reviewer');page.check('#humanVerified')
                    page.select_option('#corpusStatus', 'reviewed');page.click('#save')
                    expect(page.locator('#status')).to_contain_text('État : reviewed')
                    row = store.revisions('photo-1')[0]
                    assert row['status'] == 'reviewed' and row['seed']['review_id'] == 'a'*32
                    page.select_option('#revisionSelect', '')
                    page.select_option('#revisionSelect', row['object_id'])
                    expect(page.locator('#status')).to_contain_text('Révision rechargée')
                    expect(page.locator('#extent')).to_have_value('toute la personne visible, sans son voisin')
                    page.locator('#exhaustiveClasses input[value="person"]').check()
                    page.locator('#subjectChoices input').check();page.check('#photoConfirmed')
                    page.click('#savePhotoReview')
                    expect(page.locator('#status')).to_contain_text('Inventaire de la photo enregistré')
                    page.click('#corpusExport')
                    expect(page.locator('#status')).to_contain_text('Corpus relu exporté')
                    data = json.loads(sorted(store.output.glob('corpus-reviewed-*.json'))[-1].read_text(encoding='utf-8'))
                    assert data['objects'][0]['detection_eligible']
                    page.click('#refreshCoverage');expect(page.locator('#coverage')).to_contain_text('masques relus')
                    if screenshot: page.screenshot(path=str(screenshot), full_page=True)
                    assert before == source.read_bytes() and seed_before == seed.read_bytes()
                    assert not errors, errors
                    print(json.dumps({'passed': True, 'javascript_errors': errors, 'source_and_seed_unchanged': True,
                        'review_gate': True, 'ai_draft_excluded': True, 'proposal_reloaded': True, 'photo_inventory_and_export': True}))
                finally: browser.close()
        finally:
            server.shutdown();server.server_close();thread.join(3)
            assert not thread.is_alive()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--edge', type=Path, required=True)
    parser.add_argument('--screenshot', type=Path)
    args = parser.parse_args();run(args.edge, args.screenshot)
