"""Search for a supported native edge around a proposed completion."""

import numpy as np

from guided_contour_displacement import contour_tracks
from guided_cutout_completion import REACH, connected_growth
from study_guided_cutout_cnn import dilate


LUMA = np.array([.2126,.7152,.0722],dtype=np.float32)
MODES = ("rgb","gray","hybrid")


def edge_evidence(rgb, track, offsets):
    y,x,_ = track.T
    columns = x[:,None] + offsets
    taps = np.arange(6)

    def side(indices):
        samples = rgb[y[:,None,None],indices.clip(0,rgb.shape[1]-1)].astype(np.float32)/255
        gray = samples @ LUMA
        color_median = np.median(samples,axis=2)
        gray_median = np.median(gray,axis=2)
        color_mad = np.median(np.abs(samples-color_median[:,:,None]),axis=2)
        gray_mad = np.median(np.abs(gray-gray_median[:,:,None]),axis=2)
        return (color_median,gray_median,color_mad,gray_mad,
                samples[:,:,:2].mean(axis=2),gray[:,:,:2].mean(axis=2))

    left,left_gray,left_mad,left_gray_mad,left_edge,left_gray_edge = side(columns[:,:,None]-1-taps)
    right,right_gray,right_mad,right_gray_mad,right_edge,right_gray_edge = side(columns[:,:,None]+taps)
    color_delta = np.sqrt(np.mean((left-right)**2,axis=2))
    gray_delta = np.abs(left_gray-right_gray)
    color_spread = np.sqrt(np.mean((left_mad+right_mad)**2,axis=2))
    gray_spread = left_gray_mad+right_gray_mad
    fine_color = np.sqrt(np.mean((left_edge-right_edge)**2,axis=2))
    fine_gray = np.abs(left_gray_edge-right_gray_edge)
    color = color_delta/(.025+color_spread)
    gray = gray_delta/(.025+gray_spread)
    color = 6*color/(color+3)+2*fine_color
    gray = 6*gray/(gray+3)+2*fine_gray
    hybrid = np.maximum(.9*color,.8*gray)+.20*np.minimum(color,gray)
    valid = (columns>=6) & (columns<=rgb.shape[1]-6)
    return {name:np.where(valid,score,0)
            for name,score in zip(MODES,(color,gray,hybrid))}


def follow_path(evidence, offsets, start, end):
    """Solve the strongest connected edge path between two fixed endpoints."""
    dist = np.abs(offsets[:,None]-offsets[None,:])
    transition = np.where(dist<=2,-.32*dist,-np.inf)
    unary = evidence - .025*np.abs(offsets)
    total = np.full(len(offsets),-np.inf)
    total[start] = unary[0,start]
    parents = np.empty(unary.shape,dtype=np.int16)
    for i in range(1,len(unary)):
        scores = total[:,None]+transition
        parents[i] = scores.argmax(axis=0)
        total = unary[i]+scores.max(axis=0)
    if not np.isfinite(total[end]):
        return None
    chosen = [end]
    for i in range(len(unary)-1,0,-1):
        chosen.append(parents[i,chosen[-1]])
    return offsets[chosen[::-1]]


def anchored_paths(evidence, offsets, max_gap):
    peak_index = (evidence-.025*np.abs(offsets)).argmax(axis=1)
    peak = evidence[np.arange(len(evidence)),peak_index]
    strong = peak>=1.55
    supported = strong & (np.convolve(strong.astype(np.int8),np.ones(5,dtype=np.int8),"same")>=3)
    anchors = np.flatnonzero(supported)
    breaks = np.flatnonzero(np.diff(anchors)>max_gap+1)+1
    for group in np.split(anchors,breaks):
        if len(group)<4 or group[-1]-group[0]<8:
            continue
        first,last = group[0],group[-1]
        path = follow_path(evidence[first:last+1],offsets,peak_index[first],peak_index[last])
        if path is not None:
            yield np.arange(first,last+1),path


def trace_axis(rgb, guide, proposed, outputs, width, max_gap):
    offsets = np.arange(-width,width+1,2)
    for track in contour_tracks(proposed):
        y,x,_ = track.T
        direction = np.where(proposed[y,x],1,-1)
        first = x-(direction<0)
        columns = first[:,None]+direction[:,None]*np.arange(REACH+1)
        in_frame = (columns>=0)&(columns<guide.shape[1])
        indices = columns.clip(0,guide.shape[1]-1)
        spanning = np.logical_and.accumulate(in_frame & proposed[y[:,None],indices],axis=1)
        hits = spanning & guide[y[:,None],indices]
        stops = hits.argmax(axis=1)
        bridges = hits.any(axis=1)&(stops>0)
        if np.count_nonzero(bridges)<4:
            continue
        edge = edge_evidence(rgb,track,offsets)
        for name, scores in edge.items():
            for rows, path in anchored_paths(scores,offsets,max_gap):
                for row,delta in zip(rows,path):
                    if not bridges[row]:
                        continue
                    start = first[row]+delta
                    stop = columns[row,stops[row]]
                    if (stop-start)*direction[row]<=0:
                        continue
                    left,right = (start,stop) if direction[row]>0 else (stop+1,start+1)
                    outputs[name][y[row],max(0,left):min(guide.shape[1],right)] = True


def repair_corridors(rgb, guide, proposed, width=16, max_gap=96):
    if width < 2 or width%2 or max_gap < 1:
        raise ValueError("Corridor width must be positive and even, and gap must be positive")
    output = {name:np.zeros_like(guide) for name in MODES}
    if np.any(proposed & ~guide):
        trace_axis(rgb,guide,proposed,output,width,max_gap)
        trace_axis(rgb.swapaxes(0,1),guide.T,proposed.T,
                   {key:value.T for key,value in output.items()},width,max_gap)
    reach = dilate(guide,REACH)
    return {name:connected_growth(guide,addition & reach) for name,addition in output.items()}
