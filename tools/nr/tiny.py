"""Tiny denoiser for SSTV pictures: a 2-level U-Net on RGB plus a noise-level channel, residual output."""
import numpy as np, torch, torch.nn as nn, torch.nn.functional as F
import dn

class Tiny(nn.Module):
    def __init__(s, c=(16, 32, 48), sigma_in=True, conf_in=False):
        super().__init__()
        s.sigma_in = sigma_in; s.conf_in = conf_in
        cin = (4 if sigma_in else 3) + (1 if conf_in else 0)   # conf_in: the receiver's confidence map (0..1, 1 = trusted or unknown) as a 5th plane
        s.e0 = nn.Sequential(nn.Conv2d(cin, c[0], 3, padding=1), nn.ReLU(inplace=True), nn.Conv2d(c[0], c[0], 3, padding=1), nn.ReLU(inplace=True))
        s.d1 = nn.Sequential(nn.Conv2d(c[0], c[1], 3, stride=2, padding=1), nn.ReLU(inplace=True), nn.Conv2d(c[1], c[1], 3, padding=1), nn.ReLU(inplace=True))
        s.d2 = nn.Sequential(nn.Conv2d(c[1], c[2], 3, stride=2, padding=1), nn.ReLU(inplace=True), nn.Conv2d(c[2], c[2], 3, padding=1), nn.ReLU(inplace=True),
                             nn.Conv2d(c[2], c[2], 3, padding=1), nn.ReLU(inplace=True))
        s.u1 = nn.Sequential(nn.Conv2d(c[2] + c[1], c[1], 3, padding=1), nn.ReLU(inplace=True))
        s.u0 = nn.Sequential(nn.Conv2d(c[1] + c[0], c[0], 3, padding=1), nn.ReLU(inplace=True), nn.Conv2d(c[0], 3, 3, padding=1))
    def forward(s, x, sig=None, conf=None):
        z = torch.cat([x, sig.view(-1, 1, 1, 1).expand(-1, 1, x.shape[2], x.shape[3])], 1) if s.sigma_in else x
        if s.conf_in: z = torch.cat([z, conf if conf is not None else torch.ones_like(x[:, :1])], 1)
        a = s.e0(z); b = s.d1(a); c = s.d2(b)
        u = s.u1(torch.cat([F.interpolate(c, size=b.shape[-2:], mode='nearest'), b], 1))
        u = s.u0(torch.cat([F.interpolate(u, size=a.shape[-2:], mode='nearest'), a], 1))
        return x + u

def noise_level(x):
    """mean over planes of the vertical-difference noise estimate (the lines are independent), x float32 HxWx3 in [0,1]"""
    y = dn.to_ycc(x)
    return float(np.mean([dn.sigma_est(y[..., c]) for c in range(3)]))

_net = {}
def load(path, **kw):
    if path not in _net:
        m = Tiny(**kw); m.load_state_dict(torch.load(path, map_location='cpu', weights_only=True)); _net[path] = m.eval()
    return _net[path]

def denoise(x, path, conf=None, **kw):
    """conf: the confidence map HxW (uint8 0..255 or float 0..1) for a network with conf_in, None = unknown (all 1)"""
    m = load(path, **kw)
    t = torch.from_numpy(np.ascontiguousarray(x)).permute(2, 0, 1)[None].float()
    h, w = t.shape[-2:]; ph, pw = (-h) % 4, (-w) % 4
    t = F.pad(t, (0, pw, 0, ph), mode='reflect')
    ct = None
    if m.conf_in:
        c = np.ones((h, w), np.float32) if conf is None else (conf.astype(np.float32) / 255 if conf.dtype == np.uint8 else conf.astype(np.float32))
        ct = F.pad(torch.from_numpy(np.ascontiguousarray(c))[None, None], (0, pw, 0, ph), mode='reflect')
    with torch.no_grad(): y = m(t, torch.tensor([noise_level(x)]), ct)
    return np.clip(y[0, :, :h, :w].permute(1, 2, 0).numpy(), 0, 1)
