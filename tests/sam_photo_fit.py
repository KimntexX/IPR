"""Head adaptation calculations; explicit reference geometry and no orchestration."""
import torch
import torch.nn.functional as F


def portable_metrics(values):
    """Scalar metrics must remain safe plain values in weights-only checkpoints."""
    return {key: (value.item() if hasattr(value, 'item') else value) for key,value in values.items()}


def resized_prediction(logits,index,size):
    """Official no-cleanup mask geometry: resize RAW logits, then threshold.

    SAM clamps only its separately returned low-resolution logits. Clamping
    before interpolation can shift a boundary between unequal-sign magnitudes.
    """
    if logits.ndim!=4 or logits.shape[0]!=1 or not 0<=index<logits.shape[1] or not torch.isfinite(logits).all():
        raise ValueError('Finite single-image mask candidates required')
    return F.interpolate(logits[:,index:index+1],size=size,mode='bilinear',align_corners=False)[0,0]>0


def mask_loss(logits, target):
    if logits.ndim != 4 or target.shape != (1,1,*logits.shape[-2:]) or not torch.isfinite(logits).all():
        raise ValueError('Invalid mask logits/target')
    if not ((target==0)|(target==128)|(target==255)).all():
        raise ValueError('Unknown reference label')
    valid = target != 128
    if not valid.any() or not (target == 255).any():
        raise ValueError('Known foreground required')
    truth = (target==255).to(logits.dtype).expand_as(logits)
    bce = (F.binary_cross_entropy_with_logits(logits,truth,reduction='none')*valid).sum((-2,-1))/valid.sum()
    prob = logits.sigmoid()*valid
    dice = 1-(2*(prob*truth).sum((-2,-1))+1)/(prob.sum((-2,-1))+(truth*valid).sum((-2,-1))+1)
    return .5*bce+.5*dice


def adaptation_loss(logits, scores, target):
    if logits.shape[:2] != (1,4) or scores.shape != (1,4) or not torch.isfinite(scores).all():
        raise ValueError('Single plus three explicit candidates required')
    values = mask_loss(logits,target)
    # Truth selects a training supervision branch only, never the inference output.
    masks = .5*values[:,0].mean()+.5*values[:,1:].min(dim=1).values.mean()
    with torch.no_grad():
        pred,truth,valid = logits>0,target==255,target!=128
        ious = (pred&truth&valid).sum((-2,-1))/((pred|truth)&valid).sum((-2,-1)).clamp_min(1)
    return masks+.1*F.mse_loss(scores,ious)


def decode_candidates(model, features, points):
    embedding = features[-1]
    if model.directly_add_no_mem_embed:
        embedding = embedding+model.no_mem_embed.reshape(1,-1,1,1)
    high = [model.sam_mask_decoder.conv_s0(features[0]),model.sam_mask_decoder.conv_s1(features[1])]
    sparse,dense = model.sam_prompt_encoder(points=points,boxes=None,masks=None)
    masks,scores = [],[]
    for multiple in (False,True):
        result = model.sam_mask_decoder(image_embeddings=embedding,
            image_pe=model.sam_prompt_encoder.get_dense_pe(),sparse_prompt_embeddings=sparse,
            dense_prompt_embeddings=dense,multimask_output=multiple,repeat_image=False,high_res_features=high)
        masks.append(result[0]);scores.append(result[1])
    return torch.cat(masks,1),torch.cat(scores,1)
