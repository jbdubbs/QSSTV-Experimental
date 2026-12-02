"""Denoisers for the SSTV benchmark. Every function: float32 RGB array in [0,1], HxWx3 -> same shape. `s` is a strength knob (bigger = smoother)."""
import numpy as np, cv2
from skimage import restoration, color

def to_ycc(x):
    return cv2.cvtColor(x.astype(np.float32), cv2.COLOR_RGB2YCrCb)
def from_ycc(y):
    return np.clip(cv2.cvtColor(y.astype(np.float32), cv2.COLOR_YCrCb2RGB), 0, 1)

def u8(x): return np.clip(x * 255 + 0.5, 0, 255).astype(np.uint8)
def f32(x): return x.astype(np.float32) / 255

# ---------------------------------------------------------------- noise estimate (blind): MAD of the Laplacian response, per plane
def sigma_est(p):
    """noise rms from vertical differences: the noise is correlated along a line (the receiver filter) but independent from line to line"""
    d = np.diff(p.astype(np.float32), axis=0)
    return np.median(np.abs(d)) / 0.6745 / np.sqrt(2)

# ---------------------------------------------------------------- A1 median family
def median(x, k=3):
    return f32(np.stack([cv2.medianBlur(u8(x)[..., c], k) for c in range(3)], -1))

def median_chroma(x, k=5, kl=0):
    y = to_ycc(x)
    for c in (1, 2): y[..., c] = cv2.medianBlur(u8_plane(y[..., c]), k).astype(np.float32) / 255
    if kl: y[..., 0] = cv2.medianBlur(u8_plane(y[..., 0]), kl).astype(np.float32) / 255
    return from_ycc(y)
def u8_plane(p): return np.clip(p * 255 + 0.5, 0, 255).astype(np.uint8)

def switching_median(x, t=0.18, k=3):
    """replace a pixel by the median of its k x k only where it differs from it by more than t (any channel) -- an impulse detector"""
    m = median(x, k)
    d = np.abs(x - m).max(-1, keepdims=True)
    return np.where(d > t, m, x)

# ---------------------------------------------------------------- A2 edge-preserving
def bilateral(x, s=1.0):
    return f32(cv2.bilateralFilter(u8(x), d=5, sigmaColor=25 * s, sigmaSpace=3 * s))

def tv(x, w=0.1):
    return np.clip(restoration.denoise_tv_chambolle(x, weight=w, channel_axis=-1), 0, 1)

# ---------------------------------------------------------------- A3 patch based
def nlm(x, h=10):
    return f32(cv2.fastNlMeansDenoisingColored(u8(x), None, h, h, 5, 15))

def bm3d_rgb(x, sigma=0.1):
    import bm3d
    y = to_ycc(x)
    # BM3D on the luma/chroma planes with separate sigmas (chroma is noisier)
    out = np.empty_like(y)
    sg = [sigma, sigma * 1.2, sigma * 1.2]
    for c in range(3):
        out[..., c] = bm3d.bm3d(y[..., c].astype(np.float64), sigma_psd=sg[c], stage_arg=bm3d.BM3DStages.ALL_STAGES)
    return from_ycc(out)

def bm3d_blind(x, f=1.0):
    y = to_ycc(x)
    out = np.empty_like(y)
    import bm3d
    for c in range(3):
        sg = max(sigma_est(y[..., c]) * f, 0.003)
        out[..., c] = bm3d.bm3d(y[..., c].astype(np.float64), sigma_psd=sg, stage_arg=bm3d.BM3DStages.ALL_STAGES)
    return from_ycc(out)

# ---------------------------------------------------------------- A4 wavelet
def wavelet(x, mode='soft'):
    y = to_ycc(x)
    out = np.empty_like(y)
    for c in range(3):
        out[..., c] = restoration.denoise_wavelet(y[..., c], method='BayesShrink', mode=mode, wavelet='db4', rescale_sigma=True)
    return from_ycc(out)

# ---------------------------------------------------------------- A5/A6 chroma only, guided by luma
def box(p, r): return cv2.boxFilter(p, -1, (2 * r + 1, 2 * r + 1), normalize=True, borderType=cv2.BORDER_REFLECT)

def guided(guide, src, r, eps):
    mI, mP = box(guide, r), box(src, r)
    cov = box(guide * src, r) - mI * mP
    var = box(guide * guide, r) - mI * mI
    a = cov / (var + eps); b = mP - a * mI
    return box(a, r) * guide + box(b, r)

def chroma_blur(x, sig=2.0):
    y = to_ycc(x)
    for c in (1, 2): y[..., c] = cv2.GaussianBlur(y[..., c], (0, 0), sig)
    return from_ycc(y)

def chroma_guided(x, r=4, eps=0.01, med=5, rep=2):
    """chroma planes: median (impulses) then a guided filter steered by the luma, luma untouched"""
    y = to_ycc(x)
    for c in (1, 2):
        p = cv2.medianBlur(u8_plane(y[..., c]), med).astype(np.float32) / 255 if med else y[..., c]
        for _ in range(rep): p = guided(y[..., 0], p, r, eps)
        y[..., c] = p
    return from_ycc(y)

# ---------------------------------------------------------------- combos
def impulse_then(x, nxt, t=0.18):
    return nxt(switching_median(x, t))

def luma_chroma(x, luma_fn, chroma_fn=None):
    """filter luma with luma_fn (RGB->RGB applied to the gray image), chroma with chroma_guided"""
    y = to_ycc(x)
    g = np.repeat(y[..., :1], 3, -1)
    y[..., 0] = luma_fn(np.clip(g, 0, 1))[..., 0]
    y2 = from_ycc(y)
    return (chroma_fn or chroma_guided)(y2)
