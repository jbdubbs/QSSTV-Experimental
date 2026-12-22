#!/usr/bin/env python3
"""Makes the power profile header (src/analogofdm/aofdm_profile.h) of the analog OFDM modes from a folder of pictures.

    tools/aofdm-profile.py FOLDER > src/analogofdm/aofdm_profile.h

Each picture is cropped to 4:3, scaled to 320x240, converted to Y/Cb/Cr (Cb, Cr averaged 2x2) and transformed with the lapped
transform (MLT: a rotation across every block boundary, not at the picture edge, then a DCT-IV per block of 8; the same matrices as
the C++ in aofdm_image.cpp; luma minus 128). The profile is the mean squared coefficient of every plane x frequency class
(uv = u*8+v, u vertical).
Needs numpy and Pillow. Use pictures that are not noisy (transmitted pictures, not received ones)."""
import sys, glob, os
import numpy as np
from PIL import Image

def dct4(M):
    return np.sqrt(2 / M) * np.cos(np.pi / M * (np.arange(M)[None, :] + 0.5) * (np.arange(M)[:, None] + 0.5))
def block_diag(n, blk):
    m = np.zeros((n, n)); M = blk.shape[0]
    for b in range(n // M): m[b * M:(b + 1) * M, b * M:(b + 1) * M] = blk
    return m
def mlt(n, M=8):
    F = np.eye(n); L = M // 2
    for k in range(1, n // M):
        for j in range(L):
            th = np.pi / 4 - np.pi * (j + 0.5) / (2 * M); a, b = k * M + j, k * M - 1 - j; c, s = np.cos(th), np.sin(th)
            R = np.eye(n); R[a, a] = c; R[a, b] = s; R[b, a] = -s; R[b, b] = c; F = R @ F
    return block_diag(n, dct4(M)) @ F

def planes(rgb):
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    y = 0.299 * r + 0.587 * g + 0.114 * b
    sub = lambda c: c.reshape(c.shape[0] // 2, 2, c.shape[1] // 2, 2).mean((1, 3))
    return [y - 128.0, sub((b - y) * 0.564), sub((r - y) * 0.713)]
def coefs(p):
    h, w = p.shape; C = mlt(h) @ p @ mlt(w).T
    return C.reshape(h // 8, 8, w // 8, 8).transpose(0, 2, 1, 3).reshape(-1, 64)

def profile(folder):
    acc = np.zeros(192); n = np.zeros(192)
    for f in sorted(glob.glob(os.path.join(folder, '*'))):
        try: im = Image.open(f).convert('RGB')
        except Exception: continue
        w, h = im.size; cw = min(w, int(h * 4 / 3)); ch = int(cw * 3 / 4)
        im = im.crop(((w - cw) // 2, (h - ch) // 2, (w - cw) // 2 + cw, (h - ch) // 2 + ch)).resize((320, 240), Image.LANCZOS)
        for k, p in enumerate(planes(np.asarray(im, float))):
            c = coefs(p); acc[k * 64:(k + 1) * 64] += (c ** 2).sum(0); n[k * 64:(k + 1) * 64] += len(c)
    return np.maximum(acc / np.maximum(n, 1), 1e-3)

def lit(v):
    s = '%.6g' % v
    if '.' not in s and 'e' not in s and 'inf' not in s: s += '.0'
    return s + 'f'
def array(name, prof):
    out = ['static const float %s[192]={' % name]
    for k in range(3):
        out.append('  // ' + 'Y Cb Cr'.split()[k] + ' plane, uv = u*8+v (u: vertical frequency, v: horizontal)')
        for i in range(0, 64, 8): out.append('  ' + ', '.join(lit(v) for v in prof[k * 64 + i:k * 64 + i + 8]) + ',')
    out.append('};'); return '\n'.join(out)

if __name__ == '__main__':
    if len(sys.argv) != 2: sys.exit(__doc__)
    print('// Power profile of the analog OFDM modes: the mean energy (variance) of each of the 3 x 64 coefficient classes (plane x frequency, uv = u*8+v,\n'
          '// u vertical) of 320x240 4:2:0 pictures in the lapped transform of aofdm_image.cpp (luma minus 128). Every mode defines its power allocation\n'
          '// from this table and nothing else, so no per-picture information is sent. Measured on N pictures by tools/aofdm-profile.py. It is part of\n'
          '// the on-air format: changing a number changes the schedule.\n#pragma once\nnamespace aofdm {')
    print(array('kProfile', profile(sys.argv[1]))); print('}')
