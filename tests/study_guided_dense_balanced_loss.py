"""Repeat dense synthetic training with balanced native edit supervision."""
import argparse
from pathlib import Path

from study_guided_dense_refiner import load_guide
from study_guided_native_balanced_loss import balanced_edit_loss
from study_guided_native_sam_refiner import run


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    run(args.plan,args.output,loss_function=balanced_edit_loss,load_train_guide=load_guide)
