#!/usr/bin/env python3
"""train_tiny3.py --out models/x.pt [--target decode|src] [--width 16,32,48] [--grad W] [--edge A] [--steps N] [--tag name]
Like train_tiny2.py, with what sharpness needs:
  --target src   the target is the transmitted picture lined up with the decode (<name>_src.png): the network also undoes the blur of the receiver
  --grad W       weight of an L1 loss on the gradients (finite differences) of the picture: edges and text strokes count
  --edge A       the L1 loss of every pixel is weighted 1 + A * (gradient of the target, 0..1): edges count more than flat areas
  --pickedge P   with probability P a patch is the most edgy of 4 candidates (text and outlines are a few pixels of the picture, random patches mostly miss them)"""
import sys, os, glob, time, argparse, random
import numpy as np, torch, torch.nn.functional as F
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tiny
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: src/, data/, train2/, models/, results/ (default: where you run the script)
ap = argparse.ArgumentParser()
ap.add_argument('--steps', type=int, default=15000); ap.add_argument('--out', required=True)
ap.add_argument('--width', default='16,32,48'); ap.add_argument('--target', default='decode')
ap.add_argument('--grad', type=float, default=0.0); ap.add_argument('--edge', type=float, default=0.0); ap.add_argument('--pickedge', type=float, default=0.0)
ap.add_argument('--ident', type=float, default=0.04); ap.add_argument('--bs', type=int, default=16); ap.add_argument('--ps', type=int, default=96)
ap.add_argument('--threads', type=int, default=5); ap.add_argument('--maxpd', type=int, default=250); ap.add_argument('--lr', type=float, default=2e-3)
a = ap.parse_args()
torch.set_num_threads(a.threads); torch.manual_seed(0); random.seed(0); np.random.seed(0)
suffix = '_clean.png' if a.target == 'decode' else '_src.png'
pairs = []; refs = {}
big = 0
for cf in sorted(glob.glob(f'{W}/train2/data/*/t*_clean.png')):
    base = cf[:-10]
    tf = base + suffix
    if not os.path.exists(tf): continue
    ref = np.asarray(Image.open(tf).convert('RGB'))
    if ref.shape[0] > 300:
        if big >= a.maxpd: continue
        big += 1
    cl = np.asarray(Image.open(cf).convert('RGB'))     # the clean decode: the input of an identity pair
    refs[base] = (cl, ref)
    for nf in glob.glob(base + '_*.png'):
        if nf.endswith('_clean.png') or nf.endswith('_src.png'): continue
        x = np.asarray(Image.open(nf).convert('RGB'))
        if x.shape != ref.shape or min(x.shape[:2]) < a.ps: continue
        pairs.append((x, ref, tiny.noise_level(x.astype(np.float32) / 255)))
print(len(pairs), 'training pairs, target', a.target, flush=True)
sig_clean = {k: tiny.noise_level(v[0].astype(np.float32) / 255) for k, v in refs.items()}
keys = list(refs)
net = tiny.Tiny(tuple(int(v) for v in a.width.split(',')))
print('params', sum(p.numel() for p in net.parameters()), flush=True)
opt = torch.optim.Adam(net.parameters(), lr=a.lr)
sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, a.steps, eta_min=1e-5)
def edginess(y):   # sum of the finite differences of a uint8 patch
    f = y.astype(np.float32)
    return np.abs(np.diff(f, axis=0)).sum() + np.abs(np.diff(f, axis=1)).sum()
def gradmag(t):    # (b,3,h,w) -> (b,1,h,w) gradient magnitude of the luma, 0..~1
    y = 0.299 * t[:, 0:1] + 0.587 * t[:, 1:2] + 0.114 * t[:, 2:3]
    gx = y[..., :, 1:] - y[..., :, :-1]; gy = y[..., 1:, :] - y[..., :-1, :]
    gx = F.pad(gx, (0, 1, 0, 0)); gy = F.pad(gy, (0, 0, 0, 1))
    return torch.sqrt(gx * gx + gy * gy + 1e-8)
ch = lambda z: torch.sqrt(z ** 2 + 1e-6)
t0 = time.time()
for step in range(a.steps):
    xs, ys, ss = [], [], []
    for _ in range(a.bs):
        if random.random() < a.ident:
            k = random.choice(keys); x, y = refs[k][0], refs[k][1]; s = sig_clean[k]
        else: x, y, s = random.choice(pairs)
        h, w = x.shape[:2]
        ncand = 4 if random.random() < a.pickedge else 1
        best = None
        for _ in range(ncand):
            i = random.randint(0, h - a.ps); j = random.randint(0, w - a.ps)
            py = y[i:i + a.ps, j:j + a.ps]
            e = edginess(py) if ncand > 1 else 0
            if best is None or e > best[0]: best = (e, i, j)
        _, i, j = best
        px, py = x[i:i + a.ps, j:j + a.ps], y[i:i + a.ps, j:j + a.ps]
        if random.random() < 0.5: px, py = px[:, ::-1], py[:, ::-1]
        if random.random() < 0.5: px, py = px[::-1], py[::-1]
        xs.append(px); ys.append(py); ss.append(s)
    X = torch.from_numpy(np.stack(xs).copy()).permute(0, 3, 1, 2).float() / 255
    Y = torch.from_numpy(np.stack(ys).copy()).permute(0, 3, 1, 2).float() / 255
    S = torch.tensor(ss).float()
    P = net(X, S)
    d = P - Y
    if a.edge > 0:
        wgt = 1 + a.edge * torch.clamp(gradmag(Y) * 4, 0, 1)    # 0.25 of luma step already counts fully
        loss = (ch(d) * wgt).mean()
    else: loss = ch(d).mean()
    if a.grad > 0:
        gdx = (P[..., :, 1:] - P[..., :, :-1]) - (Y[..., :, 1:] - Y[..., :, :-1])
        gdy = (P[..., 1:, :] - P[..., :-1, :]) - (Y[..., 1:, :] - Y[..., :-1, :])
        loss = loss + a.grad * (ch(gdx).mean() + ch(gdy).mean())
    opt.zero_grad(); loss.backward(); opt.step(); sched.step()
    if step % 1000 == 0 or step == a.steps - 1: print(step, round(loss.item(), 5), round(time.time() - t0), 's', flush=True)
os.makedirs(os.path.dirname(a.out), exist_ok=True)
torch.save(net.state_dict(), a.out)
