"""Trace photo-supported contour segments with a regularized displacement path."""
import numpy as np


def optimal_shift(evidence, shifts, memory_cost):
    if evidence.shape[0]==0 or evidence.shape[1]!=len(shifts):
        raise ValueError("Invalid evidence lattice")
    steps=np.abs(shifts[:,None]-shifts[None,:])
    transition=np.where(steps<=4,steps*memory_cost,np.inf)
    cost=evidence[0].copy()
    trace=[]
    for row in evidence[1:]:
        branches=cost[:,None]-transition
        predecessor=branches.argmax(axis=0)
        cost=row+branches[predecessor,np.arange(len(shifts))]
        trace.append(predecessor)
    last=int(cost.argmax())
    path=[last]
    for predecessor in reversed(trace):
        last=int(predecessor[last])
        path.append(last)
    return shifts[path[::-1]]


def horizontal_refinement(rgb,mask,radius=32,half_window=5):
    features=rgb.astype(np.float32)/255
    pre=np.pad(features.cumsum(axis=1),((0,0),(1,0),(0,0)))
    anchors=np.arange(half_window,mask.shape[1]-half_window)
    contrast=np.zeros(mask.shape,np.float32)
    contrast[:,anchors]=np.linalg.norm(
        (pre[:,anchors+half_window]+pre[:,anchors-half_window]-2*pre[:,anchors])/half_window,axis=2)
    shift=np.arange(-radius,radius+1)
    output=mask.copy()
    tracks=[]
    running=[]
    for y,row in enumerate(mask):
        edges=np.flatnonzero(row[:-1]!=row[1:])+1
        extended=[]
        for j,x in enumerate(edges):
            left=edges[j-1] if j else 0
            right=edges[j+1] if j+1<len(edges) else len(row)
            if x-left<=radius+half_window or right-x<=radius+half_window:
                continue
            fg_left=bool(row[x-1])
            candidates=[tr for tr in running if tr[-1][2]==fg_left and abs(tr[-1][1]-x)<=9]
            if candidates:
                track=min(candidates,key=lambda tr:abs(tr[-1][1]-x))
                running.remove(track)
            else:
                track=[]
            track.append((y,int(x),fg_left))
            extended.append(track)
        tracks.extend(running)
        running=extended
    tracks.extend(running)
    accepted=0
    for track in tracks:
        if len(track)<12:
            continue
        ys,xs=np.array([item[:2] for item in track]).T
        signal=contrast[ys[:,None],xs[:,None]+shift]
        merit=signal-.0008*np.abs(shift)
        offsets=optimal_shift(merit,shift,.006)
        indices=offsets+radius
        measured=signal[np.arange(len(ys)),indices]
        if measured.mean()<.025 or (measured-signal[:,radius]).mean()<.012:
            continue
        for (y,x,fg_left),offset in zip(track,offsets,strict=True):
            if offset<0:
                output[y,x+offset:x]=not fg_left
            elif offset>0:
                output[y,x:x+offset]=fg_left
        accepted+=1
    return output,accepted


def propose(rgb,seed):
    x,num_x=horizontal_refinement(rgb,seed)
    y,num_y=horizontal_refinement(rgb.transpose(1,0,2),seed.T)
    y=y.T
    combined=np.where(x==y,x,seed)
    return {"base":seed,"x_path":x,"y_path":y,"agree":combined,
            "removals_two_axes":seed&(x|y)},{"horizontal":num_x,"vertical":num_y}
