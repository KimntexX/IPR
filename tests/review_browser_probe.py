"""Optional browser workflow check; fake runtime by default, real model on request."""
import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import sync_playwright,expect

from click_segmentation import sha256
from segmentation_review import Review,server_for
from test_segmentation_review import fixture


@contextmanager
def service(args):
    if args.manifest:
        with tempfile.TemporaryDirectory() as output:
            yield Review(args.manifest,args.checkpoint,args.model_sha256,output)
    else:
        with fixture() as (_,review):yield review


def run(args):
    with service(args) as review:
        reference_hashes={c['truth']:sha256(c['truth']) for c in review.cases.values()}
        first=next(iter(review.cases))
        server,token=server_for(review)
        worker=threading.Thread(target=lambda:server.serve_forever(poll_interval=.02));worker.start()
        errors=[]
        try:
            with sync_playwright() as p:
                browser=p.chromium.launch(executable_path=str(args.edge),headless=True)
                try:
                    page=browser.new_page(viewport={'width':1440,'height':1100})
                    page.on('pageerror',lambda e:errors.append(str(e)))
                    page.goto(f'http://127.0.0.1:{server.server_port}/#token={token}')
                    expect(page.locator('#caseSelect option')).to_have_count(len(review.cases)+1)
                    page.select_option('#caseSelect',first)
                    expect(page.locator('#status')).to_contain_text('Photo prête',timeout=30000)
                    self_model=review.model
                    box=page.locator('#clicks').bounding_box()
                    def click(point):page.mouse.click(box['x']+point[0]*box['width'],box['y']+point[1]*box['height'])
                    point=[.7729296527,.6059661621] if args.manifest else [.2,.2]
                    click(point)
                    expect(page.locator('.candidate')).to_have_count(3,timeout=15000)
                    expect(page.locator('#status')).to_contain_text('Propositions prêtes')
                    page.locator('.candidate').nth(0).click()
                    page.check('#reference')
                    expect(page.locator('#comparison')).to_contain_text('IoU')
                    assert review.ref is not None
                    page.uncheck('#reference')
                    click([.79,.40] if args.manifest else [.3,.3])
                    expect(page.locator('#status')).to_contain_text('Propositions prêtes')
                    assert len(review.last['points'])==2
                    assert review.last['previous_mask_input']
                    assert review.model is self_model
                    page.click('#save')
                    expect(page.locator('#status')).to_contain_text('Essai enregistré')
                    records=list(review.output.glob('*/review.json'));assert len(records)==1
                    record=json.loads(records[0].read_text(encoding='utf-8'))
                    assert len(record['points'])==2 and record['reference_revealed']
                    if args.screenshot:page.screenshot(path=str(args.screenshot))
                    page.click('#undo')
                    expect(page.locator('#status')).to_contain_text('Propositions prêtes')
                    assert len(review.last['points'])==1
                    page.click('#negative');click([.63,.65] if args.manifest else [.9,.9])
                    expect(page.locator('#status')).to_contain_text('Propositions prêtes')
                    assert review.last['labels']==[1,0]
                    page.click('#boxTool')
                    page.mouse.move(box['x']+.1*box['width'],box['y']+.1*box['height'])
                    page.mouse.down()
                    page.mouse.move(box['x']+.95*box['width'],box['y']+.95*box['height'],steps=4)
                    page.mouse.up()
                    expect(page.locator('#status')).to_contain_text('Propositions prêtes')
                    assert review.last['box'] is not None and not review.last['previous_mask_input']
                    page.click('#clearBox');expect(page.locator('#status')).to_contain_text('Propositions prêtes')
                    assert review.last['box'] is None
                    page.click('#reset')
                    expect(page.locator('.candidate')).to_have_count(0)
                    expect(page.locator('#save')).to_be_disabled()
                    page.click('#negative');click([.9,.9])
                    expect(page.locator('#status')).to_contain_text('au moins un clic positif')
                    assert not errors,errors
                    assert all(sha256(path)==digest for path,digest in reference_hashes.items())
                    import psutil
                    print(json.dumps({'passed':True,'runtime':'real SAM2 CPU' if args.manifest else 'test double',
                        'reference_hashes_unchanged':True,'clicks_saved':len(record['points']),
                        'reference_revelation_tracked':record['reference_revealed'],
                        'last_saved_predict_ms':record['predict_ms'],'negative_prompt_tested':True,
                        'process_peak_bytes':getattr(psutil.Process().memory_info(),'peak_wset',None),'page_errors':errors},ensure_ascii=False))
                finally:browser.close()
        finally:
            server.shutdown();server.server_close();worker.join(3);assert not worker.is_alive()


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--edge',type=Path,required=True);parser.add_argument('--screenshot',type=Path)
    parser.add_argument('--manifest',type=Path);parser.add_argument('--checkpoint',type=Path);parser.add_argument('--model-sha256')
    run(parser.parse_args())
