"""Optional Edge/Playwright manual-annotation workflow smoke, synthetic image only."""
import argparse
import json
from pathlib import Path
import threading

from playwright.sync_api import sync_playwright, expect

import segmentation_annotation as annotation
from click_segmentation import run as run_bench
from test_segmentation_annotation import fixture


def run(edge, screenshot):
    with fixture() as (_, source, store):
        before=source.read_bytes()
        server,token=annotation.server_for(store)
        worker=threading.Thread(target=lambda:server.serve_forever(poll_interval=.02))
        worker.start()
        errors=[]
        try:
            with sync_playwright() as playwright:
                browser=playwright.chromium.launch(executable_path=str(edge),headless=True)
                try:
                    page=browser.new_page(viewport={"width":1400,"height":1100})
                    page.on("pageerror",lambda e:errors.append(str(e)))
                    page.goto(f"http://127.0.0.1:{server.server_port}/#token={token}")
                    expect(page.locator('#caseSelect option')).to_have_count(2)
                    page.select_option('#caseSelect','photo-1')
                    expect(page.locator('#status')).to_contain_text('Photo prête')
                    page.fill('#name','objet de contrôle')
                    box=page.locator('#overlay').bounding_box()
                    def click(x,y):page.mouse.click(box['x']+x*box['width'],box['y']+y*box['height'])
                    for x,y in [( .2,.2),(.8,.2),(.8,.8),(.2,.8)]:click(x,y)
                    page.click('#closePolygon')
                    page.click('[data-tool="positive"]');click(.5,.5)
                    page.check('#completed');page.click('#save')
                    expect(page.locator('#status')).to_contain_text('Objet terminé')
                    latest=store.revisions('photo-1')[0]
                    assert latest['completed'] and len(latest['entries'])==2
                    page.select_option('#revisionSelect','')
                    page.select_option('#revisionSelect',latest['object_id'])
                    expect(page.locator('#name')).to_have_value('objet de contrôle')
                    page.click('#export')
                    expect(page.locator('#status')).to_contain_text('Manifeste exporté')
                    manifest=json.loads(sorted(store.output.glob('manifest-*.json'))[-1].read_text())
                    assert len(manifest['cases'])==1 and manifest['cases'][0]['labels']==[1]
                    result=run_bench(sorted(store.output.glob('manifest-*.json'))[-1],store.output/'bench-control.json')
                    assert len(result['records'])==3 and all(r['metrics'] is not None for r in result['records'])
                    if screenshot:page.screenshot(path=str(screenshot))
                    page.click('#undo');page.click('#save')
                    expect(page.locator('#status')).to_contain_text('Brouillon sauvegardé')
                    assert not store.revisions('photo-1')[0]['completed']
                    assert before==source.read_bytes()
                    assert not errors,errors
                    print('Browser workflow passed: polygon, positive click, completion, save, reload, export, undo, draft; source unchanged')
                finally:
                    browser.close()
        finally:
            server.shutdown();server.server_close();worker.join(3)
            assert not worker.is_alive()


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--edge',type=Path,required=True)
    parser.add_argument('--screenshot',type=Path)
    args=parser.parse_args();run(args.edge,args.screenshot)
