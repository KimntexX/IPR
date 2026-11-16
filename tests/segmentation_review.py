"""Interactive B5 prediction review, strictly separate from manual annotation."""
import argparse
import base64
import datetime
import io
import json
from pathlib import Path
import time
import uuid

import numpy as np
from PIL import Image

from click_segmentation import Sam21, metrics, read_rgb, sha256, validate_clicks, write_json
from local_bench_http import create_server, console_log

UI=Path(__file__).parent/'review_ui'


def png64(image):
    with io.BytesIO() as stream:
        Image.fromarray(image).save(stream,format='PNG',compress_level=2)
        return base64.b64encode(stream.getvalue()).decode()


def overlay(mask, uncertain=None, reference=False):
    rgba=np.zeros((*mask.shape,4),np.uint8)
    rgba[mask]=[50,225,110,120] if reference else [0,205,255,120]
    if uncertain is not None:rgba[uncertain]=[255,180,40,150]
    return png64(rgba)


class Review:
    def __init__(self, manifest, checkpoint, expected_sha, output, factory=Sam21):
        self.manifest=Path(manifest).resolve()
        data=json.loads(self.manifest.read_text(encoding='utf-8'))
        self.cases={}
        for case in data['cases']:
            if case.get('split')!='development':raise ValueError('Le prototype accepte seulement le développement, pas la réserve')
            case=dict(case)
            if case['id'] in self.cases:raise ValueError('Objet dupliqué')
            for key in ('image','truth'):
                if case.get(key):case[key]=str((self.manifest.parent/case[key]).resolve())
            self.cases[case['id']]=case
        self.checkpoint=Path(checkpoint).resolve()
        self.model_sha=sha256(self.checkpoint)
        if self.model_sha!=expected_sha.lower():raise ValueError('Empreinte du modèle incorrecte')
        self.output=Path(output).resolve()
        for case in self.cases.values():
            meta=Path(case['truth']).parent/'annotation.json'
            if meta.exists() and self.output.is_relative_to(meta.parent.parent):
                raise ValueError('Les essais doivent être enregistrés hors du dossier des références manuelles')
        self.output.mkdir(parents=True,exist_ok=True)
        self.factory=factory;self.model=None;self.rgb=None;self.image_hash=None
        self.current=None;self.session=None;self.last=None;self.history=[];self.ref=None;self.reference_seen=False;self.revision=0

    def describe(self):
        return [{'id':c['id'],'file':Path(c['image']).name,'target':c.get('diagnostic_target','Objet'),
            'camera':c.get('camera'),'reference_available':bool(c.get('truth'))} for c in self.cases.values()]

    def prepare(self, case_id):
        case=self.cases[case_id]
        digest=sha256(case['image'])
        meta=Path(case['truth']).parent/'annotation.json'
        if meta.exists() and json.loads(meta.read_text(encoding='utf-8'))['source_sha256']!=digest:
            raise ValueError("La photo a changé depuis l'annotation")
        reused=self.rgb is not None and self.image_hash==digest
        if not reused:
            import psutil
            if psutil.virtual_memory().available < (3 if self.model is None else 1)*1024**3:
                raise MemoryError('Mémoire disponible insuffisante pour cette analyse')
            self.session=None;self.last=None;self.ref=None
            self.rgb=None;self.image_hash=None
            rgb,provenance=read_rgb(case['image'],1024)
            tick=time.perf_counter()
            if self.model is None:self.model=self.factory(self.checkpoint,8)
            load_ms=(time.perf_counter()-tick)*1000
            tick=time.perf_counter();self.model.prepare(rgb)
            encode_ms=(time.perf_counter()-tick)*1000
            self.rgb,self.provenance,self.image_hash=rgb,provenance,digest
        else:
            load_ms=encode_ms=0
        self.current=case;self.session=uuid.uuid4().hex;self.last=None;self.history=[];self.ref=None;self.reference_seen=False;self.revision=0
        self.preparation={'model_load_ms':load_ms,'encode_ms':encode_ms,'cache_reused':reused}
        return {'session':self.session,'image':png64(self.rgb),'size':[self.rgb.shape[1],self.rgb.shape[0]],
            'source_size':self.provenance['oriented_source_size'],'source_sha256':digest,
            'model_load_ms':load_ms,'encode_ms':encode_ms,'cache_reused':reused,'engine':'PyTorch CPU · 8 threads · F32'}

    def check_session(self, session):
        if not self.session or session!=self.session:raise ValueError('Session périmée : rechargez la photo')

    def advance(self, session, revision):
        self.check_session(session)
        if type(revision) is not int or not self.revision < revision <= 10_000:
            raise ValueError('Demande remplacée par un état plus récent')
        self.revision=revision;self.last=None

    def clear(self, session, revision):
        self.advance(session,revision)
        return {'cleared':True,'revision':revision}

    def predict(self, session, points, labels, revision):
        self.check_session(session)
        points,labels=validate_clicks(points,labels)
        if len(points)>32:raise ValueError('Maximum 32 clics dans ce prototype')
        self.advance(session,revision)
        tick=time.perf_counter()
        with self.model.torch.inference_mode():
            masks,scores,_=self.model.predictor.predict(point_coords=points*[self.rgb.shape[1],self.rgb.shape[0]],
                point_labels=labels,multimask_output=True)
        elapsed=(time.perf_counter()-tick)*1000
        masks,scores=np.asarray(masks),np.asarray(scores)
        if (masks.ndim!=3 or masks.shape[1:]!=self.rgb.shape[:2] or scores.shape!=(len(masks),)
                or not len(masks) or not np.isfinite(scores).all() or not np.isin(masks,[0,1]).all()):
            raise ValueError('Propositions du modèle invalides')
        masks=masks.astype(bool)
        result_id=uuid.uuid4().hex
        self.last={'id':result_id,'masks':masks,'scores':scores,'points':points.tolist(),'labels':labels.tolist(),
            'predict_ms':elapsed,'reference_revealed':self.reference_seen}
        self.history.append({'result_id':result_id,'points':points.tolist(),'labels':labels.tolist(),
            'predict_ms':elapsed,'scores':scores.tolist()})
        self.history=self.history[-100:]
        return {'session':session,'result_id':result_id,'predict_ms':elapsed,
            'suggested_index':int(np.argmax(scores)),'candidates':[{'index':i,'score':float(score),
                'overlay':overlay(mask)} for i,(mask,score) in enumerate(zip(masks,scores))]}

    def checked_result(self, session, result_id, index):
        self.check_session(session)
        if self.last is None or result_id!=self.last['id']:raise ValueError('Résultat périmé, sélectionnez une proposition récente')
        if type(index) is not int or not 0<=index<len(self.last['masks']):raise ValueError('Proposition invalide')
        return self.last['masks'][index]

    def compare(self, session, result_id, index):
        mask=self.checked_result(session,result_id,index)
        if self.ref is None:
            with Image.open(self.current['truth']) as image:
                if list(image.size)!=self.provenance['oriented_source_size']:raise ValueError('Dimensions de référence incompatibles')
                original=np.array(image.convert('L'))
                if not np.isin(original,[0,128,255]).all():raise ValueError('Labels de référence invalides')
                resized=np.array(image.resize((self.rgb.shape[1],self.rgb.shape[0]),Image.Resampling.NEAREST))
            self.ref=(resized==255,resized!=128,sha256(self.current['truth']))
        truth,valid,digest=self.ref
        self.reference_seen=True
        self.last['reference_revealed']=True
        return {'metrics':metrics(mask,truth,valid),'overlay':overlay(truth,~valid,True),
            'truth_sha256':digest,'scope':'Comparaison de développement, pas une validation indépendante'}

    def save(self, session, result_id, index):
        mask=self.checked_result(session,result_id,index)
        if sha256(self.current['image'])!=self.image_hash:raise ValueError('La source a changé pendant la revue')
        folder=self.output/uuid.uuid4().hex;folder.mkdir(exist_ok=False)
        with (folder/'prediction-analysis.png').open('xb') as stream:Image.fromarray(mask.astype(np.uint8)*255).save(stream,format='PNG')
        record={'schema_version':1,'created_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),
            'origin':'model_prediction_review_not_manual_ground_truth','object_id':self.current['id'],
            'target':self.current.get('diagnostic_target'),'image_name':Path(self.current['image']).name,
            'source_sha256':self.image_hash,'manifest_sha256':sha256(self.manifest),'model_sha256':self.model_sha,
            'model':self.model.metadata,'device':'cpu','threads':8,'precision':'float32',
            'input_provenance':self.provenance,'preparation':self.preparation,
            'source_size':self.provenance['oriented_source_size'],
            'analysis_size':[self.rgb.shape[1],self.rgb.shape[0]],'points':self.last['points'],'labels':self.last['labels'],
            'previous_mask_input':False,
            'selected_index':index,'scores':self.last['scores'].tolist(),'predict_ms':self.last['predict_ms'],
            'reference_revealed':self.last['reference_revealed'],'history':self.history,
            'independent_evaluation':False,
            'prediction_sha256':sha256(folder/'prediction-analysis.png'),'tool_sha256':sha256(__file__)}
        write_json(folder/'review.json',record)
        return {'path':str(folder/'review.json')}


def server_for(review, port=0):
    def get_api(path, query):
        if path=='/api/catalog':return {'cases':review.describe(),'output':str(review.output)}
        return None
    def post_api(path, body):
        if path=='/api/prepare':return review.prepare(body['id'])
        if path=='/api/predict':return review.predict(body['session'],body['points'],body['labels'],body['revision'])
        if path=='/api/clear':return review.clear(body['session'],body['revision'])
        if path=='/api/compare':return review.compare(body['session'],body['result_id'],body['index'])
        if path=='/api/save':return review.save(body['session'],body['result_id'],body['index'])
        return None
    return create_server(UI,get_api,post_api,port)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest',type=Path);parser.add_argument('output',type=Path)
    parser.add_argument('--checkpoint',type=Path,required=True);parser.add_argument('--model-sha256',required=True)
    parser.add_argument('--ready-file',type=Path);parser.add_argument('--port',type=int,default=0)
    parser.add_argument("--log-file",type=Path)
    args=parser.parse_args()
    with console_log(args.log_file):
        review=Review(args.manifest,args.checkpoint,args.model_sha256,args.output)
        server,token=server_for(review,args.port)
        import os
        url=f'http://127.0.0.1:{server.server_port}/#token={token}'
        try:
            if args.ready_file:write_json(args.ready_file,{'url':url,'pid':os.getpid(),'output':str(review.output)})
            print(url,flush=True);server.serve_forever()
        except KeyboardInterrupt:pass
        finally:server.server_close()
