"""AI denoisers (CPU). Same signature as dn.py methods: float32 RGB [0,1] HxWx3 -> same."""
import os, numpy as np, torch, torch.nn as nn, torch.nn.functional as F
os.environ.setdefault('TORCH_HOME', os.path.join(os.environ.get('NR_WORK', os.getcwd()), 'models', 'torch'))
import deepinv as dinv
import dn
_cache = {}
def _m(name):
    if name not in _cache:
        if name == 'dncnn': _cache[name] = dinv.models.DnCNN(in_channels=3, out_channels=3, pretrained='download', device='cpu').eval()
        if name == 'drunet': _cache[name] = dinv.models.DRUNet(in_channels=3, out_channels=3, pretrained='download', device='cpu').eval()
        if name == 'scunet': _cache[name] = dinv.models.SCUNet(in_nc=3, pretrained='download').eval()
    return _cache[name]
def _t(x): return torch.from_numpy(np.ascontiguousarray(x)).permute(2, 0, 1)[None].float()
def _a(t): return np.clip(t[0].permute(1, 2, 0).numpy(), 0, 1)

def _pad(t, m=8):
    h, w = t.shape[-2:]; ph, pw = (-h) % m, (-w) % m
    return F.pad(t, (0, pw, 0, ph), mode='reflect'), h, w

def drunet(x, f=1.0, sigma=None):
    s = sigma if sigma else float(np.mean([dn.sigma_est(dn.to_ycc(x)[..., c]) for c in range(3)])) * f
    t, h, w = _pad(_t(x), 8)
    with torch.no_grad(): y = _m('drunet')(t, max(s, 0.005))
    return _a(y[..., :h, :w])
def scunet(x):
    t, h, w = _pad(_t(x), 64)
    with torch.no_grad(): y = _m('scunet')(t)
    return _a(y[..., :h, :w])
def dncnn(x):
    t, h, w = _pad(_t(x), 8)
    with torch.no_grad(): y = _m('dncnn')(t)
    return _a(y[..., :h, :w])

# ----- zero-shot Noise2Noise (Mansour & Heckel, CVPR 2023): 3 conv layers (about 21 k parameters), trained on the picture itself
class ZNet(nn.Module):
    def __init__(s, c=3, h=48):
        super().__init__(); s.a = nn.Conv2d(c, h, 3, padding=1); s.b = nn.Conv2d(h, h, 3, padding=1); s.c = nn.Conv2d(h, c, 1)
    def forward(s, x):
        x = F.leaky_relu(s.a(x), 0.1); x = F.leaky_relu(s.b(x), 0.1); return s.c(x)
def _pair(t):
    c = t.shape[1]
    k1 = torch.tensor([[0, 0.5], [0.5, 0]]).view(1, 1, 2, 2).repeat(c, 1, 1, 1)
    k2 = torch.tensor([[0.5, 0], [0, 0.5]]).view(1, 1, 2, 2).repeat(c, 1, 1, 1)
    return F.conv2d(t, k1, stride=2, groups=c), F.conv2d(t, k2, stride=2, groups=c)
def zsn2n(x, iters=1500, seed=0):
    torch.manual_seed(seed)
    t = _t(x); net = ZNet(); opt = torch.optim.Adam(net.parameters(), lr=1e-3)
    sch = torch.optim.lr_scheduler.StepLR(opt, 1000, 0.5)
    for _ in range(iters):
        a, b = _pair(t)
        pa = net(a); l_res = F.mse_loss(pa, b) / 2 + F.mse_loss(net(b), a) / 2
        with torch.no_grad(): d = net(t); da, db = _pair(d)
        l_con = (F.mse_loss(pa, db) + F.mse_loss(net(b), da)) / 2
        opt.zero_grad(); (l_res + l_con).backward(); opt.step(); sch.step()
    with torch.no_grad(): return _a(net(t))
