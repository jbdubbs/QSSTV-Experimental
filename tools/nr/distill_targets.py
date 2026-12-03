#!/usr/bin/env python3
"""distill_targets.py : SCUNet outputs ("teacher") for a sample of the training pictures and the real off-air captures -> distill/<name>_T.png (+ _X.png copy of the input).
Teacher = SCUNet(noisy), but SCUNet(switching_median(noisy)) for the impulsive conditions (qrnA, qrnB, qsb), as judged best by eye. Resumable."""
import sys, os, glob, random, hashlib
import numpy as np, cv2, torch
from PIL import Image
from multiprocessing import Pool
cv2.setNumThreads(1); torch.set_num_threads(1)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dn
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: train2/, distill/, corr/, models/ (default: where you run the script)
HELD = [h for h in os.environ.get('NR_REAL_HELDOUT', '').split(',') if h]   # names of real pictures kept out of training (for judging), without -qsstv.png
def load(p): return np.asarray(Image.open(p).convert('RGB'), np.float32) / 255
def jobs():
    random.seed(1); out = []
    allf = {}
    for f in sorted(glob.glob(f'{W}/train2/data/*/t*_*.png')):
        if f.endswith(('_clean.png', '_src.png')): continue
        b = os.path.basename(f)[:-4]; cond = b.split('_')[1]; mode = f.split('/')[-2]
        if cond in ('snr35', 'snr25'): continue
        allf.setdefault((mode, cond), []).append(f)
    for (mode, cond), fs in sorted(allf.items()):
        n = 5 if mode == 'PD120' else (14 if mode in ('BW12', 'BW8', 'R24') else 12)
        random.shuffle(fs)
        out += [(f, f'{mode}_{os.path.basename(f)[:-4]}', cond) for f in fs[:n]]
    for f in sorted(glob.glob(os.path.join(os.environ.get('NR_REAL', '/nonexistent'), '*-qsstv.png'))):   # real off-air decodes, NR_REAL=folder
        n = os.path.basename(f)[:-10]
        if n in HELD: continue
        out.append((f, 'REAL_' + n, 'real'))
    return out
def work(j):
    f, name, cond = j
    o = f'{W}/distill/{name}_T.png'
    if os.path.exists(o): return name
    import ai
    x = load(f)
    if cond in ('qrnA', 'qrnB', 'qsb'): y = ai.scunet(dn.switching_median(x, 0.18))
    else: y = ai.scunet(x)
    Image.fromarray((np.clip(x, 0, 1) * 255 + .5).astype(np.uint8)).save(f'{W}/distill/{name}_X.png')
    Image.fromarray((np.clip(y, 0, 1) * 255 + .5).astype(np.uint8)).save(o + '.tmp.png'); os.rename(o + '.tmp.png', o)
    return name
if __name__ == '__main__':
    os.makedirs(f'{W}/distill', exist_ok=True)
    J = jobs(); print(len(J), 'pictures', flush=True)
    if '--count' in sys.argv: sys.exit()
    with Pool(3) as p:
        for i, n in enumerate(p.imap_unordered(work, J)):
            if i % 50 == 0: print(i, n, flush=True)
