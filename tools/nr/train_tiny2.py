#!/usr/bin/env python3
"""train_tiny2.py --steps N --out models/x.pt [--width 16,32,48] [--chroma W] [--ident P]
Training pairs from train2/data (noisy decode, clean decode). With probability P the pair is (clean, clean) so a clean picture stays untouched."""
import sys, os, glob, time, argparse, random
import numpy as np, torch
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tiny
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: data/, train2/, models/, results/ (default: where you run the script)
ap = argparse.ArgumentParser()
ap.add_argument('--steps', type=int, default=15000); ap.add_argument('--out', required=True)
ap.add_argument('--width', default='16,32,48'); ap.add_argument('--chroma', type=float, default=0.0)
ap.add_argument('--ident', type=float, default=0.04)
ap.add_argument('--bs', type=int, default=16); ap.add_argument('--ps', type=int, default=96); ap.add_argument('--threads', type=int, default=8)
ap.add_argument('--maxpd', type=int, default=250, help='cap on pairs of the large pictures (memory)')
a = ap.parse_args()
torch.set_num_threads(a.threads); torch.manual_seed(0); random.seed(0); np.random.seed(0)
pairs = []; clean = {}
big = 0
for cf in sorted(glob.glob(f'{W}/train2/data/*/t*_clean.png')):
    base = cf[:-10]
    ref = np.asarray(Image.open(cf).convert('RGB'))
    if ref.shape[0] > 300:
        if big >= a.maxpd: continue
        big += 1
    clean[base] = ref
    for nf in glob.glob(base + '_*.png'):
        if nf.endswith('_clean.png'): continue
        x = np.asarray(Image.open(nf).convert('RGB'))
        if x.shape != ref.shape or min(x.shape[:2]) < a.ps: continue
        pairs.append((x, ref, tiny.noise_level(x.astype(np.float32) / 255)))
print(len(pairs), 'training pairs', flush=True)
sig_clean = {k: tiny.noise_level(v.astype(np.float32) / 255) for k, v in clean.items()}
refs = list(clean.items())
net = tiny.Tiny(tuple(int(v) for v in a.width.split(',')))
print('params', sum(p.numel() for p in net.parameters()), flush=True)
opt = torch.optim.Adam(net.parameters(), lr=2e-3)
sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, a.steps, eta_min=1e-5)
M = torch.tensor([[-0.168736, -0.331264, 0.5], [0.5, -0.418688, -0.081312]]).float()   # Cb, Cr from RGB (BT.601)
t0 = time.time()
for step in range(a.steps):
    xs, ys, ss = [], [], []
    for _ in range(a.bs):
        if random.random() < a.ident:
            k, y = random.choice(refs); x = y; s = sig_clean[k]
        else: x, y, s = random.choice(pairs)
        h, w = x.shape[:2]; i = random.randint(0, h - a.ps); j = random.randint(0, w - a.ps)
        px, py = x[i:i + a.ps, j:j + a.ps], y[i:i + a.ps, j:j + a.ps]
        if random.random() < 0.5: px, py = px[:, ::-1], py[:, ::-1]
        if random.random() < 0.5: px, py = px[::-1], py[::-1]
        xs.append(px); ys.append(py); ss.append(s)
    X = torch.from_numpy(np.stack(xs).copy()).permute(0, 3, 1, 2).float() / 255
    Y = torch.from_numpy(np.stack(ys).copy()).permute(0, 3, 1, 2).float() / 255
    S = torch.tensor(ss).float()
    P = net(X, S)
    ch = lambda z: torch.sqrt(z ** 2 + 1e-6).mean()
    loss = ch(P - Y)
    if a.chroma > 0: loss = loss + a.chroma * ch(torch.einsum('cr,brhw->bchw', M, P - Y))
    opt.zero_grad(); loss.backward(); opt.step(); sched.step()
    if step % 1000 == 0 or step == a.steps - 1: print(step, round(loss.item(), 5), round(time.time() - t0), 's', flush=True)
os.makedirs(os.path.dirname(a.out), exist_ok=True)
torch.save(net.state_dict(), a.out)
