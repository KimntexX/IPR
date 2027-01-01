"""Check image/mask alignment in an existing private gallery using local Edge."""
import argparse
import json
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def run(gallery, edge):
    checks, errors = [], [];comparisons = 0;identical_previews = 0
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=str(edge), headless=True)
        try:
            for width, height in [(1920, 1440), (1366, 768), (900, 1200)]:
                page = browser.new_page(viewport={'width': width, 'height': height})
                try:
                    page.on('pageerror', lambda error: errors.append(str(error)))
                    page.goto((gallery/'index.html').resolve().as_uri())
                    links = page.locator('a').evaluate_all('(els)=>els.map(a=>a.href)')
                    if not links:
                        raise AssertionError('Gallery has no photos')
                    for url in links:
                        page.goto(url)
                        page.locator('#objects button').first.click()
                        photo, overlay = page.locator('#photo'), page.locator('#overlay')
                        expect(overlay).to_be_visible()
                        page.wait_for_function('document.getElementById("overlay").complete')
                        actual, mask = photo.bounding_box(), overlay.bounding_box()
                        for component in ('x', 'y', 'width', 'height'):
                            if abs(actual[component]-mask[component]) > .1:
                                raise AssertionError(f'{url}, {width}x{height}: {actual} != {mask}')
                        sizes = [image.evaluate('(im)=>[im.naturalWidth,im.naturalHeight]')
                                 for image in (photo, overlay)]
                        if sizes[0] != sizes[1] or min(sizes[0]) <= 0:
                            raise AssertionError('Source and overlay intrinsic sizes differ')
                        page.click('#none');expect(overlay).to_be_hidden()
                        changed=page.evaluate('layers.map((item,index)=>item.previous_overlay?index:-1).filter(index=>index>=0)')
                        for index in changed:
                            page.locator('#objects button').nth(index).click()
                            current=overlay.get_attribute('src')
                            expected=page.evaluate('layers['+str(index)+'].previous_overlay')
                            page.click('#previous')
                            expect(page.locator('#details')).to_contain_text('Version affichée : avant correction')
                            expect(overlay).to_have_attribute('src',expected)
                            if expected==current:identical_previews+=1
                            page.click('#previous');expect(overlay).to_have_attribute('src',current)
                            expect(page.locator('#details')).to_contain_text('Version affichée : actuelle')
                            comparisons+=1
                    checks.append({'viewport': [width, height], 'photos_checked': len(links),
                                   'maximum_allowed_alignment_error_css_px': .1})
                finally:
                    page.close()
            if errors:
                raise AssertionError(errors)
        finally:
            browser.close()
    return {'checks': checks, 'before_after_toggles': comparisons, 'identical_display_preview_toggles': identical_previews, 'javascript_errors': errors,
            'scope': 'Display geometry only, not model contour accuracy; no annotations saved'}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gallery', type=Path, required=True)
    parser.add_argument('--edge', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(run(args.gallery, args.edge)))
