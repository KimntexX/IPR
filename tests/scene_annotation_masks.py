"""Classical native-pixel aids for visually bounded annotation drafts.

No training or inference engine. Geometry and thresholds must be declared in the
campaign guide; these masks are never automatically human-reviewed references.
"""
import numpy as np
from PIL import Image,ImageFilter


def connected_to_seeds(candidate,seeds):
    """8-connected components using scanline runs, avoiding a pixel tuple set."""
    if candidate.dtype!=bool or seeds.dtype!=bool or candidate.shape!=seeds.shape or candidate.ndim!=2:
        raise ValueError('Boolean candidate/seed planes of equal size required')
    parent=[];marked=[];runs=[];previous=[]
    def find(i):
        while parent[i]!=i:
            parent[i]=parent[parent[i]];i=parent[i]
        return i
    def union(a,b):
        a,b=find(a),find(b)
        if a!=b:parent[b]=a;marked[a]=marked[a] or marked[b]
    for y,row in enumerate(candidate):
        changes=np.diff(np.pad(row.astype(np.int8),(1,1)))
        starts=np.flatnonzero(changes==1);ends=np.flatnonzero(changes==-1)
        current=[];cursor=0
        for start,end in zip(starts,ends):
            start,end=int(start),int(end);label=len(parent)
            parent.append(label);marked.append(bool(np.any(seeds[y,start:end])))
            while cursor<len(previous) and previous[cursor][1]<start:cursor+=1
            j=cursor
            while j<len(previous) and previous[j][0]<=end:
                union(label,previous[j][2]);j+=1
            current.append((start,end,label));runs.append((y,start,end,label))
        previous=current
    result=np.zeros(candidate.shape,bool)
    for y,start,end,label in runs:
        if marked[find(label)]:result[y,start:end]=True
    return result


def branch_silhouette(rgb,roi,parameters):
    """Dark fine structure versus a local red-channel sky reference."""
    if rgb.dtype!=np.uint8 or rgb.shape!=(*roi.shape,3):raise ValueError('Native RGB8 and ROI required')
    # Work only inside the bounding rectangle, with a halo for the local model.
    yy,xx=np.where(roi)
    result=np.zeros(roi.shape,np.uint8)
    if not len(xx):raise ValueError('Empty branch ROI')
    from refine_visual_annotations import local_extrema
    radius=parameters['reference_radius_px'];blur=parameters['reference_blur_px']
    if not 1<=radius<=24 or not 1<=blur<=24:raise ValueError('Invalid local reference radius')
    halo=radius+3*blur
    x0=max(0,int(xx.min())-halo);x1=min(roi.shape[1],int(xx.max())+halo+1)
    y0=max(0,int(yy.min())-halo);y1=min(roi.shape[0],int(yy.max())+halo+1)
    red=rgb[y0:y1,x0:x1,0]
    _,upper=local_extrema(red,radius)
    background=np.asarray(Image.fromarray(upper).filter(ImageFilter.GaussianBlur(blur))).astype(np.float32)
    values=red.astype(np.float32);support=roi[y0:y1,x0:x1]
    strong=support & ((values<=parameters['absolute_strong']) |
        ((values<=parameters['strong_ratio']*background)&(background-values>=parameters['strong_delta'])))
    weak=support & ((values<=parameters['absolute_weak']) |
        ((values<=parameters['weak_ratio']*background)&(background-values>=parameters['weak_delta'])))
    connected=connected_to_seeds(weak,strong & (values<=parameters['seed_max']))
    target=result[y0:y1,x0:x1]
    target[connected]=128;target[connected & strong]=255
    return result


def boundary_band(mask,radius):
    if not isinstance(radius,int) or not 1<=radius<=192:raise ValueError('Invalid boundary band radius')
    binary=(mask==255).astype(np.uint8)
    padded=np.pad(binary,radius,mode='edge');del binary
    summed=np.cumsum(padded,axis=0,dtype=np.uint32);del padded
    np.cumsum(summed,axis=1,dtype=np.uint32,out=summed)
    summed=np.pad(summed,((1,0),(1,0)))
    width=2*radius+1
    count=summed[width:,width:]-summed[:-width,width:]-summed[width:,:-width]+summed[:-width,:-width]
    return (count>0)&(count<width*width)


def refine_branch_edits(rgb, tree, sky, previous_tree, previous_sky, radius=12):
    """Refine only the neighbourhood of human edits, preserving their intent.

    Sky edits have priority on disagreement (the last saved edit in this campaign).
    Dark candidates must connect to an existing foreground guide. Mixed pixels
    remain unknown; this is not an alpha matte or a human-reviewed reference.
    """
    planes=(tree,sky,previous_tree,previous_sky)
    if (rgb.dtype!=np.uint8 or rgb.shape!=(*tree.shape,3) or
            any(a.dtype!=np.uint8 or a.shape!=tree.shape or
                not np.isin(a,[0,128,255]).all() for a in planes)):
        raise ValueError('Matching RGB8 and native ternary masks required')
    if not isinstance(radius,int) or not 1<=radius<=24:
        raise ValueError('Invalid edit refinement radius')
    from refine_visual_annotations import local_extrema
    changed_tree=tree!=previous_tree;changed_sky=sky!=previous_sky
    base=tree.copy()
    base[changed_sky]=np.where(sky[changed_sky]==128,128,255-sky[changed_sky])
    changed=changed_tree|changed_sky
    if not changed.any():return base, np.where(base==128,128,255-base).astype(np.uint8), changed
    _,expanded=local_extrema(changed.astype(np.uint8),radius)
    region=expanded!=0
    red=rgb[:,:,0]
    _,upper=local_extrema(red,24)
    background=np.asarray(Image.fromarray(upper).filter(ImageFilter.GaussianBlur(6))).astype(np.float32)
    value=red.astype(np.float32)
    strong=(value<=3)|((value<.60*background)&(background-value>=8))
    weak=(value<=5)|((value<.82*background)&(background-value>=4))
    # Restrict the search to user-authorized edits and their small local halo.
    connected=connected_to_seeds(weak & region,(base==255)&strong&region)
    result=base.copy();result[region]=0
    result[connected]=128;result[connected&strong]=255
    return result,np.where(result==128,128,255-result).astype(np.uint8),region


def extend_dark_fringe(mask,rgb,roi,parameters):
    if rgb.dtype!=np.uint8 or rgb.shape!=(*mask.shape,3):raise ValueError('Native RGB8 required')
    if parameters.get('edge_band_radius_px'):
        roi=roi & boundary_band(mask,parameters['edge_band_radius_px'])
    yy,xx=np.where(roi)
    if not len(xx):return mask
    x0,x1=int(xx.min()),int(xx.max())+1;y0,y1=int(yy.min()),int(yy.max())+1
    maximum=rgb[y0:y1,x0:x1].max(axis=2);support=roi[y0:y1,x0:x1]
    weak=support & (maximum<=parameters['weak_max_rgb'])
    strong=support & (maximum<=parameters['strong_max_rgb'])
    if 'strong_rg_max' in parameters:
        r,g,b=np.moveaxis(rgb[y0:y1,x0:x1].astype(np.int16),-1,0)
        strong &= (r-g<=parameters['strong_rg_max'])&(g-b<=parameters['strong_gb_max'])
        weak &= (r-g<=parameters['weak_rg_max'])&(g-b<=parameters['weak_gb_max'])
    local=mask[y0:y1,x0:x1]
    joined=connected_to_seeds(weak,strong & (local==255))
    if parameters.get('replace_inside_roi'):local[support]=0
    local[joined & strong]=255
    local[joined & ~strong & (local!=255)]=128
    return mask
