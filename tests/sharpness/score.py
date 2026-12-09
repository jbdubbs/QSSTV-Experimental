#!/usr/bin/env python3
"""score.py IMAGE TRUTH : prints "<luma PSNR dB> <edge width px>" of a decoded picture of the test card (../jb60_loopback/images/card.png).

The PSNR is of the luma against the card that was sent, the picture aligned to it by shifts of +-4 px / +-3 rows (the 8 columns at each side left out).
The edge width is the mean 10-90 % rise (in picture pixels) of the colour bar edges in the bottom part of the card (rows 77.5-85.5 % of the height,
eight bars, the seven edges with a luma step of at least 20 levels); the card has them 0.8 px wide when it is scaled to the size of the picture."""
import sys
import numpy as np
from PIL import Image

def luma(im):
    return np.asarray(im.convert('YCbCr')).astype(float)[..., 0]

def psnr(a, b):
    m = np.mean((a - b) ** 2)
    return 99.0 if m == 0 else 10 * np.log10(255.0 ** 2 / m)

def aligned_psnr(d, t):
    H, W = t.shape
    best = None
    for dy in range(-3, 4):
        for dx in range(-4, 5):
            a = d[max(0, dy):min(H, H + dy), max(0, dx):min(W, W + dx)]
            b = t[max(0, -dy):min(H, H - dy), max(0, -dx):min(W, W - dx)]
            p = psnr(a[:, 8:-8], b[:, 8:-8])
            if best is None or p > best:
                best = p
    return best

def edge_width(y):
    H, W = y.shape
    prof = y[int(H * 0.775):int(H * 0.855)].mean(axis=0)
    bar = W / 8.0
    widths = []
    for k in range(1, 8):
        x0 = int(round(k * bar))
        lo = prof[int(x0 - bar * 0.75):int(x0 - bar * 0.25)].mean()
        hi = prof[int(x0 + bar * 0.25):int(x0 + bar * 0.75)].mean()
        if abs(hi - lo) < 20:
            continue
        v = (prof[int(x0 - bar * 0.4):int(x0 + bar * 0.4)] - lo) / (hi - lo)
        t10 = t90 = None
        for j in range(1, len(v)):
            if t10 is None and v[j - 1] < 0.1 <= v[j]:
                t10 = j - 1 + (0.1 - v[j - 1]) / (v[j] - v[j - 1])
            if t90 is None and v[j - 1] < 0.9 <= v[j]:
                t90 = j - 1 + (0.9 - v[j - 1]) / (v[j] - v[j - 1])
        if t10 is not None and t90 is not None:
            widths.append(t90 - t10)
    return float(np.mean(widths)) if widths else float('nan')

im = Image.open(sys.argv[1]).convert('RGB')
truth = Image.open(sys.argv[2]).convert('RGB')
if truth.size != im.size:
    truth = truth.resize(im.size, Image.BOX)
print('%.2f %.2f' % (aligned_psnr(luma(im), luma(truth)), edge_width(luma(im))))
