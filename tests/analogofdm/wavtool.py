#!/usr/bin/env python3
"""Small helpers for tests/analogofdm/run.sh (mono 16 bit wav files at 48 kHz, and picture comparison).

  wavtool.py mix OUT.wav IN.wav...      noise, then every input with noise after it (a stereo input: its left channel)
  wavtool.py noise OUT.wav SECONDS      white noise (about -58 dBFS)
  wavtool.py psnr A.png B.png           PSNR of two pictures of the same size in dB (99: identical)

The wav files that --encode writes have a RIFF size field that is not the file size, so Python's wave module sees no data: the samples
are read from the 44 byte header on.
"""
import random
import struct
import sys
import wave

RATE = 48000


def samples(path):
    with open(path, 'rb') as f:
        head = f.read(44)
        data = f.read()
    channels = struct.unpack('<H', head[22:24])[0]
    n = len(data) // 2
    v = struct.unpack('<%dh' % n, data[:2 * n])
    if channels == 2:
        v = v[0::2]
    return list(v)


def noise(seconds, amp=40):
    rnd = random.Random(1)
    return [int(rnd.gauss(0, amp)) for _ in range(int(seconds * RATE))]


def write(path, v):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(struct.pack('<%dh' % len(v), *v))


def main():
    cmd = sys.argv[1]
    if cmd == 'mix':
        out = []
        for p in sys.argv[3:]:
            out += noise(3) + samples(p)
        out += noise(3)
        write(sys.argv[2], out)
    elif cmd == 'noise':
        write(sys.argv[2], noise(float(sys.argv[3])))
    elif cmd == 'psnr':
        import numpy as np
        from PIL import Image
        a = np.asarray(Image.open(sys.argv[2]).convert('RGB'), float)
        b = np.asarray(Image.open(sys.argv[3]).convert('RGB'), float)
        if a.shape != b.shape:
            print('0')
            return
        m = ((a - b) ** 2).mean()
        print('99' if m == 0 else '%.1f' % (10 * np.log10(255.0 ** 2 / m)))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
