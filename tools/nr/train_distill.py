#!/usr/bin/env python3
"""train_distill.py --out models/x.pt --width 16,32,48 [--steps N]
Student = the shipped architecture (tiny.Tiny); target = SCUNet output (distill/*_T.png) for noisy pictures, the clean decode for the
almost-clean ones (train2 snr25/snr35) and the identity pairs. Real off-air captures (distill/REAL_*) are drawn with probability --real."""
import sys, os, glob, time, argparse, random
import numpy as np, torch, torch.nn.functional as F
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tiny
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: train2/, distill/, corr/, models/ (default: where you run the script)
ap = argparse.ArgumentParser()
ap.add_argument('--steps', type=int, default=20000); ap.add_argument('--out', required=True); ap.add_argument('--width', default='16,32,48')
ap.add_argument('--grad', type=float, default=1.0); ap.add_argument('--edge', type=float, default=4.0); ap.add_argument('--pickedge', type=float, default=0.5)
ap.add_argument('--real', type=float, default=0.15); ap.add_argument('--bs', type=int, default=16); ap.add_argument('--ps', type=int, default=96)
ap.add_argument('--threads', type=int, default=5); ap.add_argument('--lr', type=float, default=2e-3)
a = ap.parse_args()
torch.set_num_threads(a.threads); torch.manual_seed(0); random.seed(0); np.random.seed(0)
HELD = [h for h in os.environ.get('NR_REAL_HELDOUT', '').split(',') if h]
rd = lambda p: np.asarray(Image.open(p).convert('RGB'))
sim, real, ident = [], [], []
for tf in sorted(glob.glob(f'{W}/distill/*_T.png')):
    xf = tf[:-6] + '_X.png'
    if not os.path.exists(xf): continue
    if os.path.basename(tf).startswith('REAL_') and any(os.path.basename(tf)[5:-6] == h for h in HELD): continue   # held out for the comparison sheets
    x, y = rd(xf), rd(tf)
    if min(x.shape[:2]) < a.ps or x.shape != y.shape: continue
    (real if os.path.basename(tf).startswith('REAL_') else sim).append((x, y, tiny.noise_level(x.astype(np.float32) / 255)))
nhi = 0
for cf in sorted(glob.glob(f'{W}/train2/data/*/t*_clean.png')):
    base = cf[:-10]; cl = rd(cf)
    if min(cl.shape[:2]) < a.ps or cl.shape[0] > 300: continue
    ident.append((cl, cl, tiny.noise_level(cl.astype(np.float32) / 255)))
    for c in ('snr25', 'snr35'):
        nf = f'{base}_{c}.png'
        if os.path.exists(nf) and random.random() < 0.3:
            x = rd(nf)
            if x.shape == cl.shape: sim.append((x, cl, tiny.noise_level(x.astype(np.float32) / 255))); nhi += 1
print(len(sim), 'sim pairs (', nhi, 'almost clean ),', len(real), 'real,', len(ident), 'identity', flush=True)
net = tiny.Tiny(tuple(int(v) for v in a.width.split(',')))
print('params', sum(p.numel() for p in net.parameters()), flush=True)
opt = torch.optim.Adam(net.parameters(), lr=a.lr); sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, a.steps, eta_min=1e-5)
def edginess(y):
    f = y.astype(np.float32); return np.abs(np.diff(f, axis=0)).sum() + np.abs(np.diff(f, axis=1)).sum()
def gradmag(t):
    y = 0.299 * t[:, 0:1] + 0.587 * t[:, 1:2] + 0.114 * t[:, 2:3]
    gx = F.pad(y[..., :, 1:] - y[..., :, :-1], (0, 1, 0, 0)); gy = F.pad(y[..., 1:, :] - y[..., :-1, :], (0, 0, 0, 1))
    return torch.sqrt(gx * gx + gy * gy + 1e-8)
ch = lambda z: torch.sqrt(z ** 2 + 1e-6)
t0 = time.time()
for step in range(a.steps):
    xs, ys, ss = [], [], []
    for _ in range(a.bs):
        r = random.random()
        x, y, s = random.choice(real) if (r < a.real and real) else random.choice(ident) if r < a.real + 0.04 else random.choice(sim)
        h, w = x.shape[:2]; best = None
        for _ in range(4 if random.random() < a.pickedge else 1):
            i = random.randint(0, h - a.ps); j = random.randint(0, w - a.ps)
            e = edginess(y[i:i + a.ps, j:j + a.ps])
            if best is None or e > best[0]: best = (e, i, j)
        _, i, j = best
        px, py = x[i:i + a.ps, j:j + a.ps], y[i:i + a.ps, j:j + a.ps]
        if random.random() < 0.5: px, py = px[:, ::-1], py[:, ::-1]
        if random.random() < 0.5: px, py = px[::-1], py[::-1]
        xs.append(px); ys.append(py); ss.append(s)
    X = torch.from_numpy(np.stack(xs).copy()).permute(0, 3, 1, 2).float() / 255
    Y = torch.from_numpy(np.stack(ys).copy()).permute(0, 3, 1, 2).float() / 255
    P = net(X, torch.tensor(ss).float()); d = P - Y
    loss = (ch(d) * (1 + a.edge * torch.clamp(gradmag(Y) * 4, 0, 1))).mean()
    if a.grad > 0:
        gdx = (P[..., :, 1:] - P[..., :, :-1]) - (Y[..., :, 1:] - Y[..., :, :-1]); gdy = (P[..., 1:, :] - P[..., :-1, :]) - (Y[..., 1:, :] - Y[..., :-1, :])
        loss = loss + a.grad * (ch(gdx).mean() + ch(gdy).mean())
    opt.zero_grad(); loss.backward(); opt.step(); sched.step()
    if step % 1000 == 0 or step == a.steps - 1: print(step, round(loss.item(), 5), round(time.time() - t0), 's', flush=True)
os.makedirs(os.path.dirname(a.out), exist_ok=True); torch.save(net.state_dict(), a.out)
