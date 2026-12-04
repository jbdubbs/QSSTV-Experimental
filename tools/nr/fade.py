#!/usr/bin/env python3
"""fade.py in.wav out.wav --rate HZ [--k K] [--seed N] [--floor DB]
Irregular (Rician / Rayleigh) flat fading of a clean SSTV signal, like an HF path: the gain is |g(t)| with g = sqrt(K/(K+1)) + a complex Gaussian
process low-pass filtered to about --rate Hz (fade rate), scaled to mean power 1. K = 0 is Rayleigh (deep, frequent fades), larger K is milder.
The gain never goes below --floor dB (a fade into nothing would only be noise). Add the noise afterwards (impair.py --snr measures the faded signal)."""
import argparse, numpy as np
from scipy.io import wavfile
p = argparse.ArgumentParser(); p.add_argument('inp'); p.add_argument('out')
p.add_argument('--rate', type=float, default=0.5); p.add_argument('--k', type=float, default=0.0); p.add_argument('--seed', type=int, default=1)
p.add_argument('--floor', type=float, default=-30.0)
a = p.parse_args()
fs, x = wavfile.read(a.inp); x = x.astype(np.float64)
rng = np.random.default_rng(a.seed)
# the process at 100 Hz, Gaussian low-pass (sigma in time = 1/(2 pi rate)), then interpolated to the audio rate
fr = 100.0; n = int(len(x) / fs * fr) + 4
w = rng.standard_normal(n + 2000) + 1j * rng.standard_normal(n + 2000)
s = fr / (2 * np.pi * a.rate); t = np.arange(-int(4 * s), int(4 * s) + 1); h = np.exp(-0.5 * (t / s) ** 2)
g = np.convolve(w, h, 'same')[1000:1000 + n]; g /= np.sqrt(np.mean(np.abs(g) ** 2))
g = np.sqrt(a.k / (a.k + 1)) + np.sqrt(1 / (a.k + 1)) * g
amp = np.abs(g); amp /= np.sqrt(np.mean(amp ** 2)); amp = np.maximum(amp, 10 ** (a.floor / 20))
ga = np.interp(np.arange(len(x)) / fs * fr, np.arange(n), amp)
if x.ndim == 2: ga = ga[:, None]   # stereo: the same fade on both channels
wavfile.write(a.out, fs, np.clip(np.round(x * ga), -32768, 32767).astype(np.int16))
