"""Candidate head-only adaptation contract; no optimizer, data loading or updates."""
def prepare_heads(model):
    for name in ('image_encoder', 'sam_prompt_encoder', 'sam_mask_decoder'):
        if getattr(model, name, None) is None:
            raise ValueError('Expected explicit SAM2 image/prompt/mask modules')
    model.eval()
    for parameter in model.parameters():
        parameter.requires_grad_(False)
    for name in ('sam_prompt_encoder', 'sam_mask_decoder'):
        module = getattr(model, name)
        module.train()
        for parameter in module.parameters():
            parameter.requires_grad_(True)
    return {
        'total_parameters': sum(p.numel() for p in model.parameters()),
        'trainable_parameters': sum(p.numel() for p in model.parameters() if p.requires_grad),
        'trainable_modules': ['sam_prompt_encoder', 'sam_mask_decoder'],
        'frozen_image_encoder_eval': not model.image_encoder.training,
    }
