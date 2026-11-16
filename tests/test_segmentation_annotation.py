"""Manual annotation persistence, orientation and loopback API contracts."""
from contextlib import contextmanager
import json
from pathlib import Path
import tempfile
import threading
import sys
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

import numpy as np
from PIL import Image

import segmentation_annotation as annotation
import segmentation_annotation_catalog as catalog_builder
from local_bench_http import console_log
from click_segmentation import sha256


@contextmanager
def fixture():
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        source = root/'source.jpg'; Image.new('RGB', (80, 60), 'orange').save(source)
        catalog = root/'catalog.json'
        catalog.write_text(json.dumps({'cases':[{'id':'photo-1','image':'source.jpg',
            'camera':'test','session':'test-day','split':'development'}]}))
        yield root, source, annotation.Store(catalog, root/'annotations')


def payload(source):
    return {'case_id':'photo-1','source_sha256':sha256(source),'name':'rectangle',
        'completed':True,'entries':[
            {'kind':'polygon','label':255,'points':[[.2,.2],[.8,.2],[.8,.8],[.2,.8]]},
            {'kind':'click','label':1,'points':[[.5,.5]]},
            {'kind':'click','label':0,'points':[[.1,.1]]}]}


class AnnotationTests(unittest.TestCase):
    def test_console_log_restores_streams_after_error(self):
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'startup.log';before=(sys.stdout,sys.stderr)
            with self.assertRaises(RuntimeError):
                with console_log(path):
                    print('startup marker');raise RuntimeError('controlled failure')
            self.assertEqual((sys.stdout,sys.stderr),before)
            text=path.read_text(encoding='utf-8')
            self.assertIn('startup marker',text);self.assertIn('controlled failure',text)

    def test_raster_labels_and_erase_are_exact(self):
        entries=[{'kind':'polygon','label':255,'points':[[.1,.1],[.9,.1],[.9,.9],[.1,.9]]},
            {'kind':'brush','label':128,'radius':.05,'points':[[.5,.5]]},
            {'kind':'brush','label':0,'radius':.05,'points':[[.8,.8]]}]
        mask, _, _=annotation.rasterize((100,100),entries)
        self.assertEqual(mask.getpixel((50,50)),128)
        self.assertEqual(mask.getpixel((80,80)),0)
        self.assertEqual(mask.getpixel((20,20)),255)
        self.assertEqual(set(np.array(mask).ravel()),{0,128,255})

    def test_reject_invalid_gestures(self):
        for entry in [None,{'kind':'brush','points':[[.5,.5]],'label':5,'radius':.01},
                      {'kind':'brush','points':[[1,.5]],'label':255,'radius':.01},
                      {'kind':'brush','points':[[.5,.5]],'label':255,'radius':float('nan')},
                      {'kind':'polygon','points':[[.5,.5]],'label':255}]:
            with self.subTest(entry=entry),self.assertRaises(ValueError):
                annotation.rasterize((100,100),[entry])

    def test_revisions_preserve_source_and_prior_mask(self):
        with fixture() as (_,source,store):
            self.assertEqual(len(list(store.output.glob('catalog-*.json'))),1)
            original=source.read_bytes();p=payload(source);first=store.save(p)
            before=Path(first['truth']).read_bytes()
            p['object_id']=first['object_id'];p['name']='new name'
            second=store.save(p)
            self.assertNotEqual(first['truth'],second['truth'])
            self.assertEqual(second['revision'],first['revision']+1)
            self.assertEqual(Path(first['truth']).read_bytes(),before)
            self.assertEqual(source.read_bytes(),original)
            self.assertEqual(store.revisions('photo-1')[0]['name'],'new name')

    def test_prompt_must_match_completed_truth(self):
        with fixture() as (_,source,store):
            p=payload(source);p['entries'][-1]['points']=[[.5,.5]]
            with self.assertRaises(ValueError):store.save(p)
            p['completed']=False
            self.assertFalse(store.save(p)['completed'])

    def test_changed_source_is_refused(self):
        with fixture() as (_,source,store):
            p=payload(source);Image.new('RGB',(80,60),'blue').save(source)
            with self.assertRaises(ValueError):store.save(p)

    def test_export_uses_latest_completed_state(self):
        with fixture() as (_,source,store):
            p=payload(source);first=store.save(p)
            exported=json.loads(store.export().read_text())
            self.assertEqual(exported['cases'][0]['truth'],first['truth'])
            p['object_id']=first['object_id'];p['completed']=False;store.save(p)
            with self.assertRaises(ValueError):store.export()

    def test_reserve_export_is_separate_from_development(self):
        with fixture() as (root,source,store):
            catalog=root/'catalog.json';data=json.loads(catalog.read_text())
            data['cases'][0]['split']='reserve';catalog.write_text(json.dumps(data))
            reserved=annotation.Store(catalog,root/'reserved-annotations')
            reserved.save(payload(source))
            with self.assertRaises(ValueError):reserved.export()
            exported=json.loads(reserved.export('reserve').read_text())
            self.assertEqual(exported['subset'],'reserve')
            self.assertTrue(all(c['split']=='reserve' for c in exported['cases']))

    def test_orientation_preserved_between_preview_and_mask(self):
        with fixture() as (_,source,store):
            exif=Image.Exif();exif[274]=6
            Image.new('RGB',(80,60),'orange').save(source,exif=exif)
            _,info,_=store.image('photo-1')
            result=store.save(payload(source))
            with Image.open(result['truth']) as mask:
                self.assertEqual(mask.size,(60,80))
                self.assertEqual(list(mask.size),info['oriented_source_size'])

    def test_unknown_identifiers_and_object_paths_are_refused(self):
        with fixture() as (_,source,store):
            with self.assertRaises(KeyError):store.image('../../secret')
            p=payload(source);p['object_id']='../../outside'
            with self.assertRaises(ValueError):store.save(p)

    def test_queue_keeps_explored_sessions_out_of_reserve(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);(root/'one.jpg').write_bytes(b'header');(root/'variant.jpg').write_bytes(b'header')
            rows=[{'session':'known-session','root':'photos','relative_path':p,'taken':'same-time','camera':'test'}
                for p in ['one.jpg','variant.jpg']]
            data,groups=catalog_builder.build({'records':rows},{'photos':root},{'known-session'})
            self.assertEqual(len(data['cases']),1)
            self.assertEqual(groups[0]['split'],'development')
            self.assertEqual(groups[0]['capture_count_after_timestamp_dedup'],1)

    def test_queue_refuses_paths_outside_the_approved_root(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);(root/'photos').mkdir();(root/'outside.jpg').write_bytes(b'header')
            rows=[{'session':'test','root':'photos','relative_path':'../outside.jpg','taken':'time','camera':'test'}]
            with self.assertRaises(ValueError):catalog_builder.build({'records':rows},{'photos':root/'photos'},set())

    def test_loopback_api_requires_token_and_rejects_cross_origin(self):
        with fixture() as (_,source,store):
            server,token=annotation.server_for(store)
            worker=threading.Thread(target=lambda:server.serve_forever(poll_interval=.02))
            worker.start()
            base=f'http://127.0.0.1:{server.server_port}'
            try:
                with urlopen(base+'/',timeout=5) as response:
                    self.assertEqual(response.status,200)
                with self.assertRaises(HTTPError) as denied:urlopen(base+'/api/catalog',timeout=5)
                self.assertEqual(denied.exception.code,403)
                denied.exception.close()
                with self.assertRaises(HTTPError) as cross_origin:
                    urlopen(Request(base+'/api/catalog',headers={'X-IPR-Token':token,'Origin':'https://example.org'}),timeout=5)
                cross_origin.exception.close()
                with urlopen(Request(base+'/api/catalog',headers={'X-IPR-Token':token}),timeout=5) as response:
                    self.assertNotIn('image',json.load(response)['cases'][0])
                with self.assertRaises(HTTPError) as missing:
                    urlopen(Request(base+'/../../AGENTS.md',headers={'X-IPR-Token':token}),timeout=5)
                self.assertEqual(missing.exception.code,404)
                missing.exception.close()
                request=Request(base+'/api/save',data=json.dumps(payload(source)).encode(),
                    headers={'X-IPR-Token':token,'Content-Type':'application/json'})
                with urlopen(request,timeout=5) as response:self.assertTrue(json.load(response)['completed'])
            finally:
                server.shutdown();server.server_close();worker.join(timeout=3)
                self.assertFalse(worker.is_alive())


if __name__=='__main__':unittest.main()
