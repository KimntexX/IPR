"""Procedural large-object fixtures for prompt reach, not photographic training data."""
import numpy as np
import torch
from prompted_conv_segmenter import prompt_maps


def scene(rng, objects=2, horizontal=False):
    if objects not in (1, 2):
        raise ValueError('One or two objects required')
    side = 256
    background = rng.uniform(.02, .18, size=3).astype(np.float32)
    image = np.broadcast_to(background, (side, side, 3)).copy()
    primary = rng.uniform(.40, .95, size=3).astype(np.float32)
    colors = [primary, primary.copy() if rng.random() < .5 else rng.uniform(.4,.95,size=3).astype(np.float32)]
    masks, points = [], []
    for i in range(objects):
        width = int(rng.integers(32, 61))
        if objects == 1:
            left = int(rng.integers(12, 244-width))
        elif i == 0:
            left = int(rng.integers(12, 110-width))
        else:
            left = int(rng.integers(140, 250-width))
        top, bottom = int(rng.integers(12,37)), int(rng.integers(220,245))
        mask = np.zeros((side,side),np.uint8);mask[top:bottom,left:left+width]=255
        image[mask == 255] = colors[i]
        points.append([(left+width//2)/side,(bottom-9)/side])
        masks.append(mask)
    if horizontal:
        image=image.transpose(1,0,2).copy()
        masks=[m.T.copy() for m in masks]
        points=[[y,x] for x,y in points]
    return image,masks,points


def example(scene_data, selected, negative=False):
    image,masks,points=scene_data
    if not 0 <= selected < len(masks):raise ValueError('Invalid selected object')
    click_points=[points[selected]];labels=[1]
    if negative and len(masks)>1:
        click_points.append(points[1-selected]);labels.append(0)
    guides=prompt_maps(click_points,labels,256,256)
    target=torch.from_numpy(masks[selected].copy()).unsqueeze(0).unsqueeze(0)
    rgb=torch.from_numpy(image.copy()).permute(2,0,1).unsqueeze(0)
    yy,xx=np.mgrid[:256,:256]
    px,py=(int(v*256) for v in points[selected])
    far=(masks[selected]==255) & ((xx-px)**2+(yy-py)**2 >= 128**2)
    if not far.any():raise ValueError('Fixture does not exercise distant foreground')
    return rgb,target,guides,torch.from_numpy(far).unsqueeze(0).unsqueeze(0)


def training_batch(rng, batch_size):
    examples=[]
    for _ in range(batch_size):
        objects=1 if rng.random()<.25 else 2
        data=scene(rng,objects,bool(rng.integers(2)))
        examples.append(example(data,int(rng.integers(objects)),bool(rng.integers(2))))
    return tuple(torch.cat([e[i] for e in examples]) for i in range(4))


def held_out(seed):
    rng=np.random.default_rng(seed);result=[]
    for index in range(32):
        data=scene(rng,2,horizontal=bool(index%2))
        for selected in range(2):
            result.append((f'pair-{index}-{selected}',example(data,selected,negative=bool(index%3==0))))
    for index in range(16):
        result.append((f'single-{index}',example(scene(rng,1,horizontal=bool(index%2)),0)))
    return result
