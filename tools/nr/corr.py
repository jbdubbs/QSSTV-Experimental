"""Edge correction stage: b = bilateral(first network(x)); the correction net (tiny.Tiny backbone) proposes a sharper picture c from b (+ noise level of x);
the result is  b + gate(b) * (c - b).  apply2/denoise2 use the strict gate of gate2.py (real edges only) and are what the program does
(src/nr/nrpost.cpp, pipeline.py); gate_t/apply/denoise are the first, loose gate (luma gradient > 0.01), which also opened on strong
leftover noise and so made the stage a second denoiser: kept for comparison only."""
import numpy as np, torch, torch.nn.functional as F, cv2
import tiny
def bil(y, ss=6, sc=0.10): return cv2.bilateralFilter(y.astype(np.float32), -1, sc, ss)
def gate_t(b, lo=0.01, k=25.0):
    """b: (B,3,H,W) -> (B,1,H,W) in [0,1]: luma gradient above lo, widened by 2 px so both sides of an edge are covered"""
    y = 0.299 * b[:, 0:1] + 0.587 * b[:, 1:2] + 0.114 * b[:, 2:3]
    gx = F.pad(y[..., :, 1:] - y[..., :, :-1], (0, 1, 0, 0)); gy = F.pad(y[..., 1:, :] - y[..., :-1, :], (0, 0, 0, 1))
    g = torch.clamp((torch.sqrt(gx * gx + gy * gy + 1e-10) - lo) * k, 0, 1)
    return F.avg_pool2d(F.max_pool2d(g, 5, 1, 2), 3, 1, 1)
_net = {}
def apply(b, sig, path):
    if path not in _net:
        m = tiny.Tiny((16, 32, 48)); m.load_state_dict(torch.load(path, map_location='cpu', weights_only=True)); _net[path] = m.eval()
    t = torch.from_numpy(np.ascontiguousarray(b)).permute(2, 0, 1)[None].float(); h, w = t.shape[-2:]
    t = F.pad(t, (0, (-w) % 4, 0, (-h) % 4), mode='reflect')
    with torch.no_grad():
        c = _net[path](t, torch.tensor([sig])); y = t + gate_t(t) * (c - t)
    return np.clip(y[0, :, :h, :w].permute(1, 2, 0).numpy(), 0, 1)
def denoise(x, A, path):
    """x noisy float RGB; A = student A denoise function"""
    return apply(bil(A(x)), tiny.noise_level(x), path)

def apply2(b, sig, path):
    """strict-gate version: out = b + gate2(b) * (c - b)"""
    import gate2
    if path not in _net:
        m = tiny.Tiny((16, 32, 48)); m.load_state_dict(torch.load(path, map_location='cpu', weights_only=True)); _net[path] = m.eval()
    g = torch.from_numpy(gate2.gate(b))[None, None]
    t = torch.from_numpy(np.ascontiguousarray(b)).permute(2, 0, 1)[None].float(); h, w = t.shape[-2:]
    tp = F.pad(t, (0, (-w) % 4, 0, (-h) % 4), mode='reflect')
    with torch.no_grad(): c = _net[path](tp, torch.tensor([sig]))[..., :h, :w]
    y = t + g * (c - t)
    return np.clip(y[0].permute(1, 2, 0).numpy(), 0, 1)
def denoise2(x, A, path):
    return apply2(bil(A(x)), tiny.noise_level(x), path)
