"""Durable alternating resume slots for the current, source-pinned fit probe."""
import os
from pathlib import Path
import uuid
import torch


def save_slot(directory, name, payload, replace=True):
    root=Path(directory).resolve()
    if name not in ('resume-a.pt','resume-b.pt','last.pt') or not root.is_dir():
        raise ValueError('Invalid checkpoint destination')
    destination=root/name
    if not replace and destination.exists():raise FileExistsError(destination)
    temporary=root/(name+'.tmp-'+uuid.uuid4().hex)
    # Both paths are fixed children of this run's directory, never source files.
    if temporary.parent!=root or destination.parent!=root:raise ValueError('Checkpoint escaped its run')
    with temporary.open('xb') as stream:
        torch.save(payload,stream);stream.flush();os.fsync(stream.fileno())
    if replace:
        os.replace(temporary,destination)
    else:
        # Windows rename refuses an existing destination; caller holds the run lock.
        temporary.rename(destination)
    return destination


def latest_slot(directory, plan_sha256, code_sha256, model_id, max_steps=1024):
    if not isinstance(max_steps, int) or not 1 <= max_steps <= 40960:
        raise ValueError('Invalid frozen step budget')
    candidates=[];errors=[]
    for name in ('resume-a.pt','resume-b.pt'):
        path=Path(directory)/name
        if not path.exists():continue
        try:
            state=torch.load(path,map_location='cpu',weights_only=True)
            if (state['plan_sha256']!=plan_sha256 or state['code_sha256']!=code_sha256
                    or state['model_id']!=model_id or not isinstance(state['completed_steps'],int)
                    or not 0<=state['completed_steps']<=max_steps):
                raise ValueError('Checkpoint belongs to another plan/source/model')
            candidates.append((state['completed_steps'],path,state))
        except Exception as exc:errors.append({'file':name,'error':type(exc).__name__+': '+str(exc)})
    if not candidates:raise ValueError('No valid current resume checkpoint: '+str(errors))
    _,path,state=max(candidates,key=lambda item:item[0])
    return path,state,errors
