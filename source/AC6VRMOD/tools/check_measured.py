"""Check a WARP preview using bind joints, uploads and draws from one garage run.

Run blit_test --measured-preview <run>/core-joints.txt <BD number> first.
Motion is simulated. These images do not establish live world pose or ownership.
"""
import argparse
from functools import partial
from pathlib import Path
import sys

import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from archive_reviews import archive
from check_mounts import check_static,check_tracking,read
from fit_cores import ASSEMBLY
from review_images import outputs,sheet
from review_stock_garage import collect
from verify_registration import confirmed,fit,rows


def check(path,model):
    run=path.parent
    if path.name!='core-joints.txt' or model not in ASSEMBLY:
        raise ValueError('Expected a captured stock BD bind rig')
    joints=rows(path,19)
    matches=joints[joints[:,0]==model]
    if len(matches)!=1:
        raise ValueError('Missing or ambiguous bind rig')
    if model not in confirmed(run).values() or model not in collect([run]):
        raise ValueError('No matching draw and upload in this garage capture')
    expected=fit(matches[0,1:].reshape(6,3),model)
    stem=f'measured-{run.name}-{model}'
    folder=ROOT/'build'/('replay-'+stem)
    rendered=rows(folder/'fit.txt',19)
    if rendered.shape!=(1,19) or rendered[0,0]!=model or not np.allclose(
            rendered[0,1:],expected.ravel(),rtol=0,atol=2e-6):
        raise ValueError('Preview and captured rig disagree')
    load=partial(read,folder=folder)
    check_static(rendered,load)
    check_tracking(rendered[0],load)
    print(f'{model} {ASSEMBLY[model]}: garage bind rig, simulated motion, both eyes OK')
    return stem


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path',type=Path)
    parser.add_argument('model',type=int)
    args=parser.parse_args()
    stem=check(args.path,args.model)
    sheet(stem+'-views',[f'{stem}/{args.model}-{view}-{eye}' for eye in 'LR'
                         for view in (1,0,2,3)],4,358,358)
    sheet(stem+'-motion',[f'{stem}/move-{tick}-{view}-L' for tick in range(3)
                          for view in (1,0,2)],3,368,368)
    archive(outputs,f'ガレージ関節と模擬動作_{args.model}')
