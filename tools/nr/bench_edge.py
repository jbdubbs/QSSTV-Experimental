#!/usr/bin/env python3
"""bench_edge.py --methods a,b --pics 6,7,.. --modes .. --conds .. --out results/x.csv
Sharpness-aware scores against the clean decode: psnr (whole picture), epsnr (PSNR on the edge pixels: gradient of the clean luma above a threshold,
dilated 2 px: text and outlines), sharp (mean gradient magnitude of the result on those pixels / that of the clean decode: 1.0 = as sharp, 0.7 = blurred)."""
import sys, os, time, argparse, csv
import numpy as np, cv2
from multiprocessing import Pool
cv2.setNumThreads(1)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench
from PIL import Image
W = bench.W
REF = os.environ.get('NR_REF', 'clean')   # --ref src: score against the transmitted picture (lined up with the decode) instead of the clean decode
def lum(x): return (0.299 * x[..., 0] + 0.587 * x[..., 1] + 0.114 * x[..., 2]).astype(np.float32)
def grad(y):
    gx = cv2.Sobel(y, cv2.CV_32F, 1, 0, ksize=3); gy = cv2.Sobel(y, cv2.CV_32F, 0, 1, ksize=3)
    return np.sqrt(gx * gx + gy * gy)
def edge_scores(a, ref):
    yr = lum(ref); g = grad(yr)
    m = cv2.dilate((g > 0.25).astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
    if m.sum() < 50: return float('nan'), float('nan'), 0
    mse = np.mean(((a - ref) ** 2)[m]); ep = 10 * np.log10(1 / max(mse, 1e-10))
    sh = grad(lum(a))[m].mean() / max(g[m].mean(), 1e-6)
    return ep, sh, int(m.sum())
def work(job):
    mode, pic, cond, meths = job
    d = f'{W}/data/{mode}'
    ref = bench.load(f'{d}/p{pic}_{REF}.png'); x = bench.load(f'{d}/p{pic}_{cond}.png')
    if x.shape != ref.shape: return []
    out = []
    for name in meths:
        for pn, fn in bench.METHODS[name]:
            y = np.clip(fn(x), 0, 1)
            ps = 10 * np.log10(1 / max(np.mean((y - ref) ** 2), 1e-10)); ep, sh, n = edge_scores(y, ref)
            out.append((name, pn, mode, pic, cond, f'{ps:.3f}', f'{ep:.3f}', f'{sh:.4f}', n))
    return out
if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--methods', required=True); ap.add_argument('--modes', default='M2,S2,R36,R72,PD50,BW12,R24,M1')
    ap.add_argument('--pics', default='6,7,8,9,10,11,12,13'); ap.add_argument('--conds', default='snr5,snr10,snr18,snr35,qrnA')
    ap.add_argument('--out', required=True); ap.add_argument('--jobs', type=int, default=14); ap.add_argument('--ref', default='clean')
    a = ap.parse_args()
    os.environ['NR_REF'] = a.ref; REF = a.ref
    jobs = [(m, int(p), c, a.methods.split(',')) for m in a.modes.split(',') for p in a.pics.split(',') for c in a.conds.split(',')
            if os.path.exists(f'{W}/data/{m}/p{p}_{c}.png')]
    with Pool(a.jobs) as pool, open(a.out, 'w', newline='') as f:
        w = csv.writer(f); w.writerow('method,param,mode,pic,cond,psnr,epsnr,sharp,npix'.split(','))
        for rows in pool.imap_unordered(work, jobs): w.writerows(rows); f.flush()
