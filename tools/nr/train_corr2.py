"""train_corr2.py --out models/corr2_A.pt : the edge correction network, trained only inside the strict edge gate (gate2.gate, precomputed per picture;
outside it the result is the bilateral output exactly). Input: corr/*_B.png from corr_prep.py; target: the transmitted picture lined up with the decode (_src);
own pictures only."""
import sys, os, json, time, random, argparse, copy
import numpy as np, torch, torch.nn.functional as F
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tiny, corr, gate2
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: train2/, distill/, corr/, models/ (default: where you run the script)
ap = argparse.ArgumentParser(); ap.add_argument('--out', required=True); ap.add_argument('--steps', type=int, default=15000)
ap.add_argument('--threads', type=int, default=6); ap.add_argument('--bs', type=int, default=16); ap.add_argument('--ps', type=int, default=96)
a = ap.parse_args()
torch.set_num_threads(a.threads); torch.manual_seed(0); random.seed(0)
rd = lambda p: np.asarray(Image.open(p).convert('RGB'))
data = []; srcs = {}
for o, src, s in json.load(open(f'{W}/corr/index.json')):
    b = rd(o)
    if src not in srcs: srcs[src] = rd(src)
    if srcs[src].shape != b.shape or min(b.shape[:2]) < a.ps: continue
    data.append((b, srcs[src], s, gate2.gate(b.astype(np.float32) / 255)))
print(len(data), 'pairs', flush=True)
net = tiny.Tiny((16, 32, 48)); ema = copy.deepcopy(net)
opt = torch.optim.Adam(net.parameters(), lr=2e-3); sch = torch.optim.lr_scheduler.CosineAnnealingLR(opt, a.steps, eta_min=1e-5)
ch = lambda z: torch.sqrt(z ** 2 + 1e-6)
def edgy(y): f = y.astype(np.float32); return np.abs(np.diff(f, axis=0)).sum() + np.abs(np.diff(f, axis=1)).sum()
t0 = time.time()
for step in range(a.steps):
    bs_, ys, ss, gs = [], [], [], []
    for _ in range(a.bs):
        b, y, s, gg = random.choice(data); h, w = b.shape[:2]; best = None
        for _ in range(4 if random.random() < 0.6 else 1):      # corrections only matter on edges: favour edgy patches
            i = random.randint(0, h - a.ps); j = random.randint(0, w - a.ps); e = edgy(y[i:i + a.ps, j:j + a.ps])
            if best is None or e > best[0]: best = (e, i, j)
        _, i, j = best; pb, py, pg = b[i:i + a.ps, j:j + a.ps], y[i:i + a.ps, j:j + a.ps], gg[i:i + a.ps, j:j + a.ps]
        if random.random() < 0.5: pb, py, pg = pb[:, ::-1], py[:, ::-1], pg[:, ::-1]
        if random.random() < 0.5: pb, py, pg = pb[::-1], py[::-1], pg[::-1]
        bs_.append(pb); ys.append(py); ss.append(s); gs.append(pg)
    B = torch.from_numpy(np.stack(bs_).copy()).permute(0, 3, 1, 2).float() / 255
    Y = torch.from_numpy(np.stack(ys).copy()).permute(0, 3, 1, 2).float() / 255
    G = torch.from_numpy(np.stack(gs).copy()).float()[:, None]
    C = net(B, torch.tensor(ss).float()); P = B + G * (C - B); d = (P - Y) * (G > 0.01)
    gdx = (P[..., :, 1:] - P[..., :, :-1]) - (Y[..., :, 1:] - Y[..., :, :-1]); gdy = (P[..., 1:, :] - P[..., :-1, :]) - (Y[..., 1:, :] - Y[..., :-1, :])
    gdx = gdx * (G[..., :, 1:] > 0.01); gdy = gdy * (G[..., 1:, :] > 0.01)
    loss = ch(d).mean() + ch(gdx).mean() + ch(gdy).mean()
    opt.zero_grad(); loss.backward(); opt.step(); sch.step()
    with torch.no_grad():
        for pe, pn in zip(ema.parameters(), net.parameters()): pe.mul_(0.999).add_(pn.detach(), alpha=0.001)
    if step % 1000 == 0 or step == a.steps - 1: print(step, round(loss.item(), 5), round(time.time() - t0), 's', flush=True)
torch.save(ema.state_dict(), a.out)
