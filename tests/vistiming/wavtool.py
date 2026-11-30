#!/usr/bin/env python3
"""wavtool.py splice OUT IN1[:from[:to]] IN2[:from[:to]] ... [--gap S] [--snr DB --seed N --lead S]

Builds a test recording from the WAVs of the transmitter (stereo, unfinished header, 48 kHz): pieces (seconds from/to inside each input) joined with
GAP seconds of silence and optionally
band-limited noise (300-2700 Hz) at SNR dB in 2.4 kHz. Writes a mono 16 bit WAV."""
import sys, struct, argparse
import numpy as np

def read_wav(fn):
    d = open(fn, 'rb').read()
    pos = 12; ch = 1; rate = 48000
    while pos + 8 <= len(d):
        tag = d[pos:pos+4]; sz = struct.unpack('<I', d[pos+4:pos+8])[0]
        if tag == b'fmt ':
            ch = struct.unpack('<H', d[pos+10:pos+12])[0]; rate = struct.unpack('<I', d[pos+12:pos+16])[0]
        elif tag == b'data':
            body = d[pos+8:]; n = len(body)//2
            x = np.frombuffer(body[:n*2], dtype='<i2').astype(np.float64)
            if ch > 1: x = x[:len(x)//ch*ch].reshape(-1, ch)[:, 0]
            return x, rate
        pos += 8 + sz + (sz & 1)
    raise SystemExit('no data chunk in ' + fn)

def write_wav(fn, x, rate):
    x = np.clip(np.round(x), -32768, 32767).astype('<i2')
    with open(fn, 'wb') as f:
        n = len(x)*2
        f.write(b'RIFF' + struct.pack('<I', 36+n) + b'WAVE')
        f.write(b'fmt ' + struct.pack('<IHHIIHH', 16, 1, 1, rate, rate*2, 2, 16))
        f.write(b'data' + struct.pack('<I', n) + x.tobytes())

def band_noise(n, rate, rng):
    w = rng.standard_normal(n); W = np.fft.rfft(w); f = np.fft.rfftfreq(n, 1.0/rate)
    W[(f < 300) | (f > 2700)] = 0; y = np.fft.irfft(W, n)
    return y/np.sqrt(np.mean(y**2))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out'); ap.add_argument('pieces', nargs='+')
    ap.add_argument('--gap', type=float, default=0.3)
    ap.add_argument('--snr', type=float, default=None); ap.add_argument('--seed', type=int, default=1); ap.add_argument('--lead', type=float, default=1.0)
    a = ap.parse_args()
    parts = []; rate = 48000
    for p in a.pieces:
        f = p.split(':'); x, rate = read_wav(f[0])
        t0 = float(f[1]) if len(f) > 1 and f[1] else 0.0
        t1 = float(f[2]) if len(f) > 2 and f[2] else len(x)/rate
        parts.append(x[int(t0*rate):int(t1*rate)])
    gap = np.zeros(int(a.gap*rate)); sig = parts[0]
    for q in parts[1:]: sig = np.concatenate([sig, gap, q])
    amp = np.sqrt(np.mean(sig**2)); lead = np.zeros(int(a.lead*rate)); tail = np.zeros(int(10*rate))
    sig = np.concatenate([lead, sig, tail])
    if a.snr is not None:
        rng = np.random.default_rng(a.seed); sig = sig + amp*10**(-a.snr/20.0)*band_noise(len(sig), rate, rng)
    write_wav(a.out, sig, rate)

main()
