"""Balance training patch locations between actual omissions and overselection."""
import argparse
from collections import Counter
from pathlib import Path
import random

import numpy as np

from click_segmentation import sha256,write_json
from study_guided_cutout_cnn import native_patches
from study_guided_dense_refiner import load_guide
from study_guided_native_sam_refiner import run


def error_centers(error, guide):
    return np.argwhere(error&guide), np.argwhere(error&~guide)


def count_exposure(total,patches):
    for _,base,_,active,truth,*_ in patches:
        known=active&(truth!=128)
        remove=int((known&base&(truth==0)).sum())
        add=int((known&~base&(truth==255)).sum())
        total.update(patches=1,remove_pixels=remove,add_pixels=add,
                     patches_with_remove=bool(remove),patches_with_add=bool(add))


def compare(plan, output, audit_path):
    exposure={"original":Counter(),"directed":Counter()}
    def sample(rgb,truth,base,rng,**options):
        replay=random.Random()
        replay.setstate(rng.getstate())
        old=native_patches(rgb,truth,base,rng,**options)
        selected=native_patches(rgb,truth,base,replay,error_centers=error_centers,**options)
        count_exposure(exposure["original"],old)
        count_exposure(exposure["directed"],selected)
        return selected
    run(plan,output,load_train_guide=load_guide,patch_sampler=sample)
    write_json(audit_path,{"schema_version":1,"result_sha256":sha256(output),"scope":"extraction, before minibatch sampling",
                           "counts":exposure,"reserved_test_opened":False})
    print(exposure,flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("audit_path",type=Path)
    args=parser.parse_args()
    compare(args.plan,args.output,args.audit_path)
