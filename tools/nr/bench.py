#!/usr/bin/env python3
"""bench.py --modes M2,R36 --out results/trad.csv [--methods name,...] [--conds ...]
Runs every method configuration on data/<mode>/p<i>_<cond>.png and scores it against data/<mode>/p<i>_clean.png.
Rows: method,param,mode,pic,cond,psnr,ssim,dE,ms"""
import sys, os, time, argparse, csv, itertools
import numpy as np, cv2
from PIL import Image
from multiprocessing import Pool
cv2.setNumThreads(1)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dn
from skimage.metrics import structural_similarity as ssim
from skimage.color import rgb2lab, deltaE_ciede2000

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: src/, data/, train2/, models/, results/ (default: where you run the script)
def _lazy(fn_name, *a, **k):
    def f(x):
        import ai
        return getattr(ai, fn_name)(x, *a, **k)
    return f
def _then_ai(fn_name, *a, **k):
    def f(x):
        import ai
        return getattr(ai, fn_name)(dn.switching_median(x, 0.18), *a, **k)
    return f
AI = {
    'dncnn':    [('-', _lazy('dncnn'))],
    'drunet':   [(f'f{f}', _lazy('drunet', f)) for f in (1.5, 2.5, 4.0)],
    'scunet':   [('-', _lazy('scunet'))],
    'zsn2n':    [('1500', _lazy('zsn2n'))],
    'sw+drunet': [(f'f{f}', _then_ai('drunet', f)) for f in (1.5, 2.5, 4.0)],
    'sw+scunet': [('-', _then_ai('scunet'))],
    'sw+zsn2n': [('1500', _then_ai('zsn2n'))],
}

METHODS = {
    'none':        [('-', lambda x: x)],
    'median3':     [('-', lambda x: dn.median(x, 3))],
    'median5':     [('-', lambda x: dn.median(x, 5))],
    'swmed':       [(f't{t}', (lambda t: lambda x: dn.switching_median(x, t))(t)) for t in (0.10, 0.18, 0.28)],
    'medchroma':   [(f'k{k}', (lambda k: lambda x: dn.median_chroma(x, k))(k)) for k in (3, 5, 7)],
    'bilateral':   [(f's{s}', (lambda s: lambda x: dn.bilateral(x, s))(s)) for s in (0.7, 1.0, 1.5, 2.2)],
    'tv':          [(f'w{w}', (lambda w: lambda x: dn.tv(x, w))(w)) for w in (0.05, 0.1, 0.2, 0.35)],
    'nlm':         [(f'h{h}', (lambda h: lambda x: dn.nlm(x, h))(h)) for h in (6, 10, 16, 24)],
    'wavelet':     [('soft', lambda x: dn.wavelet(x))],
    'bm3d':        [(f'f{f}', (lambda f: lambda x: dn.bm3d_blind(x, f))(f)) for f in (0.8, 1.2)],
    'chromablur':  [(f'sig{s}', (lambda s: lambda x: dn.chroma_blur(x, s))(s)) for s in (1.5, 2.5, 4.0)],
    'chromaguide': [(f'r{r}e{e}', (lambda r, e: lambda x: dn.chroma_guided(x, r, e))(r, e)) for r, e in ((3, 0.005), (4, 0.01), (6, 0.02))],
    # combinations
    'sw+nlm':      [(f'h{h}', (lambda h: lambda x: dn.nlm(dn.switching_median(x, 0.18), h))(h)) for h in (6, 10, 16)],
    'sw+bm3d':     [(f'f{f}', (lambda f: lambda x: dn.bm3d_blind(dn.switching_median(x, 0.18), f))(f)) for f in (0.8, 1.2)],
    'sw+chroma':   [(f'r{r}e{e}', (lambda r, e: lambda x: dn.chroma_guided(dn.switching_median(x, 0.18), r, e))(r, e)) for r, e in ((3, 0.005), (4, 0.01), (6, 0.02))],
    'sw+nlmL+chroma': [(f'h{h}', (lambda h: lambda x: dn.luma_chroma(dn.switching_median(x, 0.18), lambda g: dn.nlm(g, h)))(h)) for h in (6, 10, 16)],
    'sw+bm3d+chroma': [(f'f{f}', (lambda f: lambda x: dn.luma_chroma(dn.switching_median(x, 0.18), lambda g: dn.bm3d_blind(g, f)))(f)) for f in (0.8, 1.2)],
}

def _tiny(path, **kw):
    def f(x):
        import tiny
        return tiny.denoise(x, W + '/models/' + path, **kw)
    return f
import glob as _g
for _p in sorted(_g.glob(W + '/models/tiny*.pt')):
    _n = os.path.basename(_p)[:-3]
    _w = tuple(int(v) for v in _n.split('_')[1:] if v.isdigit()) or (16, 32, 48)
    AI[_n] = [('-', _tiny(os.path.basename(_p), c=_w, sigma_in=('nosig' not in _n)))]
METHODS.update(AI)
def load(p): return np.asarray(Image.open(p).convert('RGB'), np.float32) / 255

def score(a, ref):
    mse = np.mean((a - ref) ** 2)
    ps = 10 * np.log10(1 / max(mse, 1e-10))
    ss = ssim(a, ref, channel_axis=-1, data_range=1.0)
    de = float(np.mean(deltaE_ciede2000(rgb2lab(ref), rgb2lab(a))))
    return ps, ss, de

def work(job):
    mode, pic, cond, meths = job
    d = f'{W}/data/{mode}'
    ref = load(f'{d}/p{pic}_clean.png'); x = load(f'{d}/p{pic}_{cond}.png')
    if x.shape != ref.shape: return []
    rows = []
    for name in meths:
        for pname, fn in METHODS[name]:
            t = time.perf_counter(); y = fn(x); ms = (time.perf_counter() - t) * 1000
            ps, ss, de = score(np.clip(y, 0, 1), ref)
            rows.append((name, pname, mode, pic, cond, f'{ps:.3f}', f'{ss:.4f}', f'{de:.3f}', f'{ms:.0f}'))
    return rows

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--modes', default='M2,R36'); ap.add_argument('--out', required=True)
    ap.add_argument('--methods', default=','.join(m for m in METHODS if m not in AI))
    ap.add_argument('--conds', default='snr0,snr3,snr5,snr8,snr10,snr13,snr18,snr25,qrnA,qrnB,qsb')
    ap.add_argument('--pics', default='0,1,2,3,4,5'); ap.add_argument('--jobs', type=int, default=4)
    a = ap.parse_args()
    meths = a.methods.split(',')
    jobs = [(m, int(p), c, meths) for m in a.modes.split(',') for p in a.pics.split(',') for c in a.conds.split(',')
            if os.path.exists(f'{W}/data/{m}/p{p}_{c}.png')]
    os.makedirs(os.path.dirname(a.out) or '.', exist_ok=True)
    with Pool(a.jobs) as pool, open(a.out, 'w', newline='') as f:
        w = csv.writer(f); w.writerow('method,param,mode,pic,cond,psnr,ssim,dE,ms'.split(','))
        for rows in pool.imap_unordered(work, jobs):
            w.writerows(rows); f.flush()
