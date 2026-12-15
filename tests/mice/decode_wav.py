#!/usr/bin/env python3
"""An independent Bell 202 / AX.25 / Mic-E decoder for the wav files of tests/mice/app.cpp (nothing of the program's own code is used).
   decode_wav.py file.wav   (tries 1200 and 300 baud) prints one line per packet, with the baud rate in front: SRC>DEST,PATH lat lon message symbol text"""
import sys
import numpy as np

def load(fn):
    # by hand: the RIFF size of the program's own wav files is not filled in (the wave module stops at it)
    import struct
    raw = open(fn, 'rb').read()
    assert raw[:4] == b'RIFF' and raw[8:12] == b'WAVE'
    pos = 12
    ch = fs = None
    while pos + 8 <= len(raw):
        tag, size = raw[pos:pos + 4], struct.unpack('<I', raw[pos + 4:pos + 8])[0]
        if tag == b'fmt ':
            fmt, ch, fs, _, _, bits = struct.unpack('<HHIIHH', raw[pos + 8:pos + 24])
            assert fmt == 1 and bits == 16
        elif tag == b'data':
            data = raw[pos + 8:pos + 8 + size]
            break
        pos += 8 + size + (size & 1)
    x = np.frombuffer(data[:len(data) // 2 * 2], dtype='<i2').astype(np.float64)
    if ch > 1:
        x = x[:len(x) // ch * ch].reshape(-1, ch)[:, 0]
    return x, fs

def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc ^ 0xFFFF

def frames_from_bits(bits):
    """bits: list of 0/1 after NRZI. yields frames (bytes, FCS removed) with a good FCS"""
    out = []
    s = ''.join('1' if b else '0' for b in bits)
    parts = s.split('01111110')
    for p in parts[1:-1]:
        if len(p) < 8 * 19:
            continue
        # remove stuffed zeros
        d = []
        ones = 0
        ok = True
        for ch in p:
            if ch == '1':
                ones += 1
                if ones >= 7:
                    ok = False
                    break
                d.append(1)
            else:
                if ones == 5:
                    ones = 0
                    continue
                ones = 0
                d.append(0)
        if not ok or len(d) % 8:
            continue
        by = bytes(sum(d[i + k] << k for k in range(8)) for i in range(0, len(d), 8))
        if crc16(by[:-2]) == by[-2] | (by[-1] << 8):
            out.append(by[:-2])
    return out

MODES = {1200: (1200.0, 2200.0), 300: (1600.0, 1800.0)}

def demod(x, fs, baud=1200):
    mark, space = MODES[baud]
    spb = fs / baud
    assert abs(spb - round(spb)) < 1e-9
    spb = int(round(spb))
    n = np.arange(len(x))
    def energy(f):
        z = x * np.exp(-2j * np.pi * f * n / fs)
        c = np.concatenate(([0], np.cumsum(z)))
        w = c[spb:] - c[:-spb]          # window ending at sample i+spb-1
        return np.abs(w) ** 2
    d = energy(mark) - energy(space)  # >0 mark
    found = []
    for off in range(spb):
        idx = np.arange(off, len(d), spb)
        tone = d[idx] > 0
        # NRZI: no change = 1
        bits = (tone[1:] == tone[:-1]).astype(int).tolist()
        for f in frames_from_bits(bits):
            if f not in found:
                found.append(f)
    return found

def addr(b):
    call = ''.join(chr(c >> 1) for c in b[:6]).strip()
    ssid = (b[6] >> 1) & 15
    return call + ('-%d' % ssid if ssid else '')

def mice(f):
    dest = f[0:6]
    src = addr(f[7:14])
    i = 14
    path = []
    if not f[13] & 1:
        while True:
            path.append(addr(f[i:i + 7]))
            last = f[i + 6] & 1
            i += 7
            if last:
                break
    info = f[i + 2:]
    dc = ''.join(chr(c >> 1) for c in dest[:6])
    if info[:1] not in (b'`', b"'"):
        return None
    dig, bit = [], []
    for c in dc:
        if c.isdigit():
            dig.append(int(c)); bit.append(0)
        elif 'P' <= c <= 'Y':
            dig.append(ord(c) - 80); bit.append(1)
        elif 'A' <= c <= 'J':
            dig.append(ord(c) - 65); bit.append(1)
        else:
            dig.append(0); bit.append(1 if c in 'KZ' else 0)
    lat = dig[0] * 10 + dig[1] + (dig[2] * 10 + dig[3] + (dig[4] * 10 + dig[5]) / 100) / 60
    if not bit[3]:
        lat = -lat
    d = info[1] - 28 + (100 if bit[4] else 0)
    if 190 <= d <= 199: d -= 190
    elif 180 <= d <= 189: d -= 80
    m = info[2] - 28
    if m >= 60: m -= 60
    h = info[3] - 28
    lon = d + (m + h / 100) / 60
    if bit[5]: lon = -lon
    msg = 7 - (bit[0] * 4 + bit[1] * 2 + bit[2])
    names = ['Off Duty', 'En Route', 'In Service', 'Returning', 'Committed', 'Special', 'Priority', 'Emergency']
    sym = chr(info[8]) + chr(info[7])
    route = dc + (',' + ','.join(path) if path else '')
    return '%s>%s lat=%.4f lon=%.4f msg=%s sym=%s text=%r' % (src, route, lat, lon, names[msg], sym, info[9:].decode('latin1'))

if __name__ == '__main__':
    x, fs = load(sys.argv[1])
    for baud in (1200, 300):
        for f in demod(x, fs, baud):
            r = mice(f)
            print(('[%d baud] ' % baud) + r if r else 'other frame %d bytes' % len(f))
