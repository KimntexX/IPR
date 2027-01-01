"""Explicit data, prompt and bounded feature-cache contracts for SAM adaptation."""
from collections import OrderedDict
import random
from pathlib import Path

import numpy as np
import torch
import torch.nn.functional as F


def check_disjoint(train,validation):
    if not train or not validation or any(r['split']!='train' for r in train) or any(r['split']!='validation' for r in validation):
        raise ValueError('Explicit train and validation required')
    for key in ('source_sha256','capture_id','leakage_group'):
        if {r[key] for r in train}&{r[key] for r in validation}:
            raise ValueError(key+' crosses partitions')
    for row in train:
        if row['camera']=='Canon EOS 60D' and '2025-10-05'<=row['leakage_group'].split('|')[-1]<='2025-10-15':
            raise ValueError('Confirmed reserved trip is quarantined')


def training_prompt(example,seed,step,device='cuda'):
    """Recorded guides half the time; extra TRAIN-only known interior prompts."""
    rng=random.Random(seed*1000003+step)
    points=list(example['points']);labels=list(example['labels'])
    if step%2:
        for label in (1,0):
            candidates=example['positive' if label else 'negative']
            count=rng.randint(1,2) if label else rng.randint(0,2)
            for _ in range(count):
                if len(candidates):
                    y,x=candidates[rng.randrange(len(candidates))]
                    points.append([(int(x)+.5)/256,(int(y)+.5)/256]);labels.append(label)
    coords=torch.tensor(points,dtype=torch.float32,device=device)[None]*1024
    return coords,torch.tensor(labels,dtype=torch.int32,device=device)[None]


def prompt_interiors(target):
    small=F.interpolate(torch.from_numpy(target.copy())[None,None].float(),size=(256,256),mode='nearest-exact').to(torch.uint8)
    candidates=[]
    for label in (255,0):
        binary=(small==label).float()
        interior=F.avg_pool2d(binary,5,stride=1,padding=2)==1
        candidates.append(np.argwhere(interior[0,0].numpy()))
    return small,candidates[0],candidates[1]


class FeatureCache:
    """Only raw frozen-encoder features cached; trainable projections stay live."""
    def __init__(self,model,directory,max_bytes=512*1024**2):
        self.model=model;self.directory=Path(directory);self.directory.mkdir(parents=True,exist_ok=True)
        self.maximum=max_bytes;self.live=OrderedDict();self.bytes=0

    def get(self,key,rgb):
        if key in self.live:
            features=self.live.pop(key);self.live[key]=features;return features
        path=self.directory/(key+'.pt')
        if path.exists():
            record=torch.load(path,map_location='cpu',weights_only=True)
            if record['key']!=key:raise ValueError('Feature cache identity changed')
            features=[v.cuda() for v in record['features']]
        else:
            from sam2.utils.transforms import SAM2Transforms
            transform=SAM2Transforms(resolution=1024,mask_threshold=0,max_hole_area=0,max_sprinkle_area=0)
            with torch.no_grad():features=self.model.image_encoder(transform(rgb)[None].cuda())['backbone_fpn']
            with path.open('xb') as stream:torch.save({'key':key,'features':[v.cpu() for v in features]},stream)
        size=sum(v.numel()*v.element_size() for v in features)
        while self.live and self.bytes+size>self.maximum:
            _,old=self.live.popitem(last=False);self.bytes-=sum(v.numel()*v.element_size() for v in old)
        if size<=self.maximum:self.live[key]=features;self.bytes+=size
        return features

    def clear(self):
        self.live.clear();self.bytes=0
