#!/usr/bin/env python3
"""teacher5.py: SCUNet targets for distill5/ (step 4 of #218). First copies the real off-air pictures that have a confidence map
(NR_REALCONF/<recording>/, minus the recordings in NR_REAL_HELDOUT) to distill5/REALF_<recording>_<picture>_X.png/_C.png, then writes
distill5/<name>_T.png for every _X.png without one: SCUNet(switching median(x)) for the impulsive and fading conditions (as in
distill_targets.py), plain SCUNet for the others and the real pictures. Resumable."""
import sys, os, glob, shutil
import numpy as np, cv2, torch
from PIL import Image
from multiprocessing import Pool
cv2.setNumThreads(1); torch.set_num_threads(1)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dn
W = os.environ.get('NR_WORK', os.getcwd()); D = W + '/distill5'
RF = os.environ.get('NR_REALCONF', '/nonexistent')   # real off-air pictures decoded with --batch --confidence, one folder per recording
HELD5 = [h for h in os.environ.get('NR_REAL_HELDOUT', '').split(',') if h]   # recordings (folder names) kept out of training
IMPULSIVE = ('qrnA', 'qrnB', 'qrnC', 'qsb', 'fadeA', 'fadeB', 'fadeC', 'fadeD')
def load(p): return np.asarray(Image.open(p).convert('RGB'), np.float32) / 255
def work(xf):
    o = xf[:-6] + '_T.png'
    if os.path.exists(o): return
    import ai
    x = load(xf); cond = os.path.basename(xf)[:-6].rsplit('_', 1)[1]
    y = ai.scunet(dn.switching_median(x, 0.18)) if cond in IMPULSIVE else ai.scunet(x)
    Image.fromarray((np.clip(y, 0, 1) * 255 + .5).astype(np.uint8)).save(o + '.tmp.png'); os.rename(o + '.tmp.png', o)
if __name__ == '__main__':
    n = 0
    for p in sorted(glob.glob(RF + '/*/*.png')):
        rec = p.split('/')[-2]
        if rec in HELD5: continue
        m = os.path.join(os.path.dirname(p), '.confidence', os.path.basename(p))
        if not os.path.exists(m): continue
        b = f'{D}/REALF_{rec}_{os.path.basename(p)[:-4]}'.replace('_', '-').replace('REALF-', 'REALF_', 1) + '_real'
        if not os.path.exists(b + '_X.png'): shutil.copy(p, b + '_X.png'); shutil.copy(m, b + '_C.png')
        n += 1
    print(n, 'real pictures', flush=True)
    J = [f for f in sorted(glob.glob(D + '/*_X.png')) if not os.path.exists(f[:-6] + '_T.png')]
    print(len(J), 'targets to make', flush=True)
    with Pool(3) as p:
        for i, _ in enumerate(p.imap_unordered(work, J)):
            if i % 100 == 0: print(i, flush=True)
    print('teacher done', flush=True)
