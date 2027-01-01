"""An obsolete guidance click can be removed without undoing a hand-drawn mask."""
import argparse
import copy
import json
from pathlib import Path
import threading

from playwright.sync_api import expect,sync_playwright

from click_segmentation import sha256
from segmentation_training_corpus import server_for
from test_segmentation_corpus import fixture,reviewed


def run(edge):
    with fixture() as (_,source,store):
        payload=reviewed(source);payload['entries'].insert(1,{'kind':'click','label':1,'points':[[.95,.95]]})
        initial=store.save({**payload,'status':'draft'});mask_before=sha256(initial['truth'])
        nonclicks=copy.deepcopy([e for e in initial['entries'] if e['kind']!='click'])
        source_before=sha256(source);server,token=server_for(store)
        thread=threading.Thread(target=lambda:server.serve_forever(poll_interval=.02));thread.start();errors=[]
        try:
            with sync_playwright() as play:
                browser=play.chromium.launch(executable_path=str(edge),headless=True)
                try:
                    page=browser.new_page(viewport={'width':1400,'height':1000});page.on('pageerror',lambda e:errors.append(str(e)))
                    page.goto(f'http://127.0.0.1:{server.server_port}/#token={token}')
                    page.select_option('#caseSelect','photo-1');expect(page.locator('#status')).to_contain_text('Photo prête')
                    page.select_option('#revisionSelect',initial['object_id'])
                    expect(page.locator('#status')).to_contain_text('Révision rechargée')
                    expect(page.locator('#guidanceList button')).to_have_count(3)
                    page.get_by_role('button',name='Retirer le clic positif 1',exact=True).click()
                    expect(page.locator('#guidanceList button')).to_have_count(2)
                    expect(page.locator('#status')).to_contain_text('contour est inchangé')
                    page.click('#undo')
                    expect(page.locator('#guidanceList button')).to_have_count(3)
                    page.get_by_role('button',name='Retirer le clic positif 1',exact=True).click()
                    expect(page.locator('#guidanceList button')).to_have_count(2)
                    page.check('#completed');page.select_option('#corpusStatus','corrected');page.click('#save')
                    expect(page.locator('#status')).to_contain_text('Révision 2 enregistrée')
                    corrected=store.revisions('photo-1')[0]
                    assert corrected['status']=='corrected' and not corrected['human_verified']
                    assert corrected['labels']==[1,0] and corrected['truth_sha256']==mask_before
                    assert [e for e in corrected['entries'] if e['kind']!='click']==nonclicks
                    # Reload the same vector list on the same page: cached guide buttons must stay actionable.
                    page.select_option('#revisionSelect',initial['object_id'])
                    expect(page.locator('#status')).to_contain_text('Révision rechargée')
                    expect(page.locator('#guidanceList button')).to_have_count(2)
                    page.get_by_role('button',name='Retirer le clic négatif 2',exact=True).click()
                    expect(page.locator('#guidanceList button')).to_have_count(1)
                    page.check('#completed');page.select_option('#corpusStatus','reviewed')
                    page.fill('#reviewer','test reviewer');page.check('#humanVerified');page.click('#save')
                    expect(page.locator('#status')).to_contain_text('Révision 3 enregistrée')
                    row=store.revisions('photo-1')[0]
                    assert row['human_verified'] and row['status']=='reviewed' and row['labels']==[1]
                    assert row['truth_sha256']==mask_before and sha256(initial['truth'])==mask_before
                    assert sha256(source)==source_before and not errors
                finally:browser.close()
        finally:
            server.shutdown();server.server_close();thread.join(3);assert not thread.is_alive()
    return {'passed':True,'individual_click_removal':True,'same_page_reload_buttons_work':True,'guidance_removal_undo':True,
            'polygon_brush_gestures_unchanged':True,'source_and_mask_sha256_unchanged':True,
            'explicit_human_review_still_required':True,'javascript_errors':errors}


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--edge',type=Path,required=True)
    print(json.dumps(run(p.parse_args().edge)))
