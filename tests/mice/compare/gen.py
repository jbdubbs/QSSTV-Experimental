#!/usr/bin/env python3
"""Test audio for comparing packet receivers: many Mic-E packets (varied call signs, positions, messages, comment lengths, paths) as AFSK,
48 kHz mono 16 bit, with a channel that can be made bad: noise (SNR in 3 kHz), one tone weaker (de-emphasis), tuning offset, sender clock
error and slow fading. Writes <out>.wav and <out>.truth (the frames as hex, one per line). Written independently of the program's C++ code.
  gen.py out --baud 1200 --count 100 --snr 14 --tilt 6 --offset 30 --clock 1 --fade 10 --seed 1"""
import argparse, struct, random
import numpy as np

def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc ^ 0xFFFF

def addr(call, ssid, last, h=0):
    b = bytearray((ord(c) << 1) for c in call.ljust(6))
    b.append(0x60 | (ssid << 1) | (0x80 if h else 0) | (1 if last else 0))
    return bytes(b)

def mice_frame(rng):
    call = ''.join(rng.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ') for _ in range(rng.choice([1, 2]))) + str(rng.randint(0, 9)) + ''.join(rng.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ') for _ in range(rng.randint(1, 3)))
    call = call[:6]
    ssid = rng.randint(0, 15)
    lat = rng.uniform(-89.9, 89.9); lon = rng.uniform(-179.9, 179.9)
    msg = rng.randint(0, 6)   # M0 .. M6
    bits = 7 - msg
    lt = int(abs(lat) * 6000 + 0.5); ln = int(abs(lon) * 6000 + 0.5)
    ld, lm, lh = lt // 6000, (lt % 6000) // 100, lt % 100
    od, om, oh = ln // 6000, (ln % 6000) // 100, ln % 100
    dig = [ld // 10, ld % 10, lm // 10, lm % 10, lh // 10, lh % 10]
    flags = [bits & 4, bits & 2, bits & 1, lat >= 0, od <= 9 or od >= 100, lon < 0]
    dest = ''.join(chr((80 if f else 48) + d) for d, f in zip(dig, flags))
    if od <= 9: d = od + 90
    elif od <= 99: d = od
    elif od <= 109: d = od - 20
    else: d = od - 100
    spd = 800 + rng.choice([0, 0, 0, 5, 23, 61]); crs = 400 + rng.choice([0, 0, 0, 90, 251, 359])
    info = bytes([ord('`'), d + 28, (om + 60 if om < 10 else om) + 28, oh + 28, spd // 10 + 28, (spd % 10) * 10 + crs // 100 + 28, crs % 100 + 28,
                  ord(rng.choice('>[-bkj')), ord('/')])
    info += ''.join(rng.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -') for _ in range(rng.choice([0, 7, 7, 15, 30]))).encode()
    path = rng.choice([[], ['WIDE1-1'], ['WIDE1-1', 'WIDE2-1'], ['WIDE2-2']])
    f = addr(dest, 0, False) + addr(call, ssid, not path)
    for i, p in enumerate(path):
        c, s = (p.split('-') + ['0'])[:2]
        f += addr(c, int(s), i == len(path) - 1)
    return f + bytes([3, 0xF0]) + info

def tones_of(frame, baud):
    flags = int(round(0.3 * baud / 8))
    raw = []
    fl = [0, 1, 1, 1, 1, 1, 1, 0]
    for _ in range(flags): raw += fl
    d = frame + struct.pack('<H', crc16(frame))
    ones = 0
    for byte in d:
        for i in range(8):
            bit = (byte >> i) & 1
            raw.append(bit)
            if bit:
                ones += 1
                if ones == 5: raw.append(0); ones = 0
            else: ones = 0
    for _ in range(3): raw += fl
    t = []; sp = 0
    for b in raw:
        if not b: sp ^= 1
        t.append(sp)
    return t

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out'); ap.add_argument('--baud', type=int, default=1200); ap.add_argument('--count', type=int, default=100)
    ap.add_argument('--snr', type=float, default=None, help='dB in 3 kHz'); ap.add_argument('--tilt', type=float, default=0, help='dB, the space tone weaker (negative: the mark)')
    ap.add_argument('--offset', type=float, default=0, help='Hz, all tones'); ap.add_argument('--clock', type=float, default=0, help='percent')
    ap.add_argument('--fade', type=float, default=0, help='depth in dB'); ap.add_argument('--fade-rate', type=float, default=0.4)
    ap.add_argument('--gap', type=float, default=1.5); ap.add_argument('--seed', type=int, default=1)
    a = ap.parse_args()
    rng = random.Random(a.seed); nrng = np.random.default_rng(a.seed)
    fs = 48000
    mark, space = (1200.0, 2200.0) if a.baud == 1200 else (1600.0, 1800.0)
    bit = fs / a.baud / (1 + a.clock / 100)
    sg = 10 ** (-a.tilt / 20) if a.tilt >= 0 else 1.0
    mg = 1.0 if a.tilt >= 0 else 10 ** (a.tilt / 20)
    chunks = []; truth = []
    for _ in range(a.count):
        fr = mice_frame(rng); truth.append(fr.hex())
        t = tones_of(fr, a.baud)
        n = int(len(t) * bit)
        idx = np.minimum((np.arange(n) / bit).astype(int), len(t) - 1)
        sp = np.array(t)[idx]
        f = np.where(sp == 1, space, mark) + a.offset
        ph = 2 * np.pi * np.cumsum(f) / fs
        amp = np.where(sp == 1, sg, mg)
        chunks.append((0.5 * amp * np.sin(ph)).astype(np.float64))
        chunks.append(np.zeros(int(fs * (a.gap + rng.uniform(0, 0.5)))))
    x = np.concatenate([np.zeros(fs)] + chunks)
    if a.fade > 0:
        tt = np.arange(len(x)) / fs
        g = 10 ** (-a.fade * 0.5 * (1 + np.sin(2 * np.pi * a.fade_rate * tt)) / 20)
        x = x * g
    if a.snr is not None:
        p = 0.5 * 0.5 ** 2   # signal power of a 0.5 amplitude tone
        sigma = np.sqrt(p / 10 ** (a.snr / 10) * (fs / 2 / 3000))
        x = x + nrng.normal(0, sigma, len(x))
    y = np.clip(x * 32767, -32768, 32767).astype('<i2')
    with open(a.out + '.wav', 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(y) * 2) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 1, fs, fs * 2, 2, 16) + b'data' + struct.pack('<I', len(y) * 2) + y.tobytes())
    open(a.out + '.truth', 'w').write('\n'.join(truth) + '\n')

main()
