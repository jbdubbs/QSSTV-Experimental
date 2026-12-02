#!/usr/bin/env python3
"""qrn.py in.wav out.wav --rate BURSTS_PER_S --amp RMS_MULT [--seed N]
Adds impulsive static (QRN crackle) to a 16 bit mono WAV: Poisson bursts 0.5-12 ms long of band-limited (300-2700 Hz) noise,
amplitude AMP times the file's RMS (log-uniform 0.5x..1.5x of that)."""
import os
import sys, argparse
import numpy as np
import importlib.util
spec = importlib.util.spec_from_file_location('impair', os.path.abspath(os.path.dirname(os.path.abspath(__file__)) + '/../../tests/slant/sweep/impair.py'))
src = open(spec.origin).read().replace('\nmain()\n', '\n')   # use read_wav/write_wav/band_noise without running main
ns = {}
exec(compile(src, 'impair', 'exec'), ns)
ap = argparse.ArgumentParser()
ap.add_argument('inp'); ap.add_argument('out')
ap.add_argument('--rate', type=float, required=True)
ap.add_argument('--amp', type=float, required=True)
ap.add_argument('--seed', type=int, default=1)
a = ap.parse_args()
x, sr = ns['read_wav'](a.inp)
rng = np.random.default_rng(a.seed)
rms = np.sqrt(np.mean(x ** 2))
n = len(x)
nb = rng.poisson(a.rate * n / sr)
y = x.copy()
for _ in range(nb):
    p = rng.integers(0, n)
    L = int(sr * rng.uniform(0.0005, 0.012))
    e = min(n, p + L)
    b = ns['band_noise'](max(L, 64), sr, rng)[:e - p]
    win = np.hanning(len(b)) if len(b) > 2 else 1
    y[p:e] += b * win * rms * a.amp * np.exp(rng.uniform(np.log(0.5), np.log(1.5)))
ns['write_wav'](a.out, y, sr)
