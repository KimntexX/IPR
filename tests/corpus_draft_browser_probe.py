"""Isolated Edge check: preserve unfinished drafts and release controls on network failure."""
import argparse
import json
from pathlib import Path
import threading

from playwright.sync_api import expect, sync_playwright

from segmentation_training_corpus import server_for
from test_segmentation_corpus import fixture


def run(edge):
    with fixture() as (_, source, store):
        original=source.read_bytes();server,token=server_for(store)
        thread=threading.Thread(target=lambda:server.serve_forever(poll_interval=.02));thread.start()
        errors=[]
        try:
            with sync_playwright() as play:
                browser=play.chromium.launch(executable_path=str(edge),headless=True)
                try:
                    page=browser.new_page(viewport={"width":1400,"height":1000})
                    page.on("pageerror",lambda e:errors.append(str(e)))
                    url=f"http://127.0.0.1:{server.server_port}/#token={token}"
                    page.goto(url);page.select_option("#caseSelect","photo-1")
                    expect(page.locator("#status")).to_contain_text("Photo prête")
                    page.fill("#name","tracé manuel à conserver")
                    box=page.locator("#overlay").bounding_box()
                    for x,y in [(.2,.2),(.8,.2)]:
                        page.mouse.click(box["x"]+x*box["width"],box["y"]+y*box["height"])
                    page.click("#corpusExport")
                    expect(page.locator("#status")).to_contain_text("Contour encore ouvert")
                    page.click("#saveDraft")
                    expect(page.locator("#status")).to_contain_text("au moins trois points")
                    assert store.revisions("photo-1")==[]
                    page.mouse.click(box["x"]+.5*box["width"],box["y"]+.8*box["height"])
                    page.click("#saveDraft")
                    expect(page.locator("#status")).to_contain_text("Révision 1 enregistrée")
                    expect(page.locator("#saveDraft")).to_be_enabled()
                    first=store.revisions("photo-1")[0]
                    assert len(first["entries"])==1 and len(first["entries"][0]["points"])==3
                    assert first["points"]==[] and first["status"]=="draft"
                    assert not first["human_verified"] and not first["segmentation_eligible"]
                    page.select_option("#corpusStatus","reviewed");page.check("#humanVerified")
                    page.click("#saveDraft")
                    expect(page.locator("#status")).to_contain_text("Révision 2 enregistrée")
                    expect(page.locator("#corpusStatus")).to_have_value("draft")
                    expect(page.locator("#humanVerified")).not_to_be_checked()
                    page.click("#corpusExport")
                    expect(page.locator("#status")).to_contain_text("Aucun masque relu")
                    assert not list(store.output.glob("corpus-reviewed-*.json"))
                    page.fill("#name","tracé conservé après délai")
                    # Model an unresponsive fetch that honours AbortController, without a 30 s wait.
                    page.evaluate("""() => {
                        window.realFetch=window.fetch;window.realSetTimeout=window.setTimeout;
                        window.setTimeout=(f,ms,...args)=>realSetTimeout(f,ms===30000?25:ms,...args);
                        window.stall='/api/save';
                        window.fetch=(url,options)=>String(url).startsWith(window.stall)
                            ?new Promise((resolve,reject)=>options.signal.addEventListener('abort',
                                ()=>reject(new DOMException('aborted','AbortError'))))
                            :window.realFetch(url,options);
                    }""")
                    page.click("#saveDraft")
                    expect(page.locator("#status")).to_contain_text("Délai du serveur dépassé")
                    expect(page.locator("#saveDraft")).to_be_enabled()
                    expect(page.locator("#caseSelect")).to_be_enabled()
                    assert store.revisions("photo-1")[0]["revision"]==2
                    page.evaluate("window.stall='/api/revisions'")
                    page.click("#saveDraft")
                    expect(page.locator("#status")).to_contain_text("Révision 3 enregistrée")
                    expect(page.locator("#status")).to_contain_text("Liste des objets non actualisée")
                    expect(page.locator("#saveDraft")).to_be_enabled()
                    page.evaluate("window.fetch=window.realFetch;window.setTimeout=window.realSetTimeout")
                    page.reload();page.select_option("#caseSelect","photo-1")
                    expect(page.locator("#status")).to_contain_text("Photo prête")
                    page.select_option("#revisionSelect",first["object_id"])
                    expect(page.locator("#status")).to_contain_text("Révision rechargée")
                    expect(page.locator("#name")).to_have_value("tracé conservé après délai")
                    row=store.revisions("photo-1")[0]
                    assert row["revision"]==3 and row["truth_sha256"]==first["truth_sha256"]
                    assert row["status"]=="draft" and not row["human_verified"]
                    assert source.read_bytes()==original and not errors
                finally:browser.close()
        finally:
            server.shutdown();server.server_close();thread.join(3)
            assert not thread.is_alive()
    return {"passed":True,"draft_reloaded":True,"export_review_gate_preserved":True,
            "unfinished_contour_preserved":True,"timeout_releases_controls":True,
            "saved_revision_survives_refresh_timeout":True,"javascript_errors":errors}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--edge",type=Path,required=True)
    args=parser.parse_args();print(json.dumps(run(args.edge)))
