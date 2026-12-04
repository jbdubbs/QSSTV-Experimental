#!/usr/bin/env python3
"""gen_conf.py [jobs]: noisy training pictures WITH the receiver's confidence map (issue #218, step 4) -> distill5/<mode>_t<k>_<cond>_X.png + _C.png
1. the simulated pictures of the first distillation set (distill/<name>_X.png, not REAL_), decoded again by the current receiver (noise blanker,
   averaged phase) with --confidence: same source picture, mode, condition and noise seed as train2 (gen_train2.py);
2. new conditions, 10 random source pictures per mode each: irregular fading (fade.py, Rician/Rayleigh at different fade rates) and heavy crackle.
Decoder: NR_QSSTV (a frozen copy, so rebuilding the program does not disturb it). Resumable."""
import os, sys, glob, random, shutil, tempfile, subprocess
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen
W = gen.W; OUT = W + '/distill5'; HERE = os.path.dirname(os.path.abspath(__file__))
MODES = ['M2', 'S2', 'R36', 'R72', 'PD50', 'BW12', 'R24', 'M1', 'S1', 'BW8', 'PD120']
# new conditions: (snr dB, fade rate Hz, Rician K) or crackle (snr, bursts/s, amplitude)
FADE = {'fadeA': (12, 0.12, 2.0), 'fadeB': (10, 0.06, 0.0), 'fadeC': (15, 0.3, 0.0), 'fadeD': (6, 0.04, 1.0)}   # 20 m fades take seconds to tens of seconds
QRNC = {'qrnC': (15, 15.0, 8.0)}

def impair(wav, nw, c, seed, t):
    if c in FADE:
        snr, rate, k = FADE[c]
        subprocess.run([sys.executable, HERE + '/fade.py', wav, t + '/f.wav', '--rate', str(rate), '--k', str(k), '--seed', str(seed)], check=True)
        subprocess.run([sys.executable, gen.IMPAIR, t + '/f.wav', nw, '--snr', str(snr), '--seed', str(seed)], check=True)
    elif c in QRNC:
        snr, rate, amp = QRNC[c]
        subprocess.run([sys.executable, gen.IMPAIR, wav, t + '/q.wav', '--snr', str(snr), '--seed', str(seed)], check=True)
        subprocess.run([sys.executable, HERE + '/qrn.py', t + '/q.wav', nw, '--rate', str(rate), '--amp', str(amp), '--seed', str(seed)], check=True)
    else: gen.impair(wav, nw, c, seed, t)

def decode(wav, out):
    h = gen.mkhome(); o = tempfile.mkdtemp(dir=W + '/tmp')
    try:
        gen.run([gen.QSSTV, '--batch', '--confidence', '--min-complete', '0', '-o', o, wav], h)
        f = sorted(glob.glob(o + '/*.png'))
        if not f: print('NO PICTURE', wav, file=sys.stderr); return
        m = o + '/.confidence/' + os.path.basename(f[0])
        if not os.path.exists(m): print('NO MAP', wav, file=sys.stderr); return
        shutil.copy(m, out + '_C.png'); shutil.copy(f[0], out + '_X.png')
    finally:
        shutil.rmtree(h, ignore_errors=True); shutil.rmtree(o, ignore_errors=True)

def job(j):
    mode, k, c = j
    out = f'{OUT}/{mode}_t{k:04d}_{c}'
    if os.path.exists(out + '_X.png'): return
    h = gen.mkhome(); t = tempfile.mkdtemp(dir=W + '/tmp')
    try:
        wav = f'{t}/c.wav'
        gen.run([gen.QSSTV, '--encode', f'{W}/train2/src/t{k:04d}.png', '--mode', mode, '--wav-out', wav], h)
        nw = f'{t}/n.wav'
        impair(wav, nw, c, 5000 + k, t)
        decode(nw, out)
    finally:
        shutil.rmtree(h, ignore_errors=True); shutil.rmtree(t, ignore_errors=True)

def jobs():
    J = []
    for f in sorted(glob.glob(W + '/distill/*_X.png')):
        b = os.path.basename(f)[:-6]
        if b.startswith('REAL_'): continue
        mode, t, c = b.split('_'); J.append((mode, int(t[1:]), c))
    random.seed(5); n = len(glob.glob(f'{W}/train2/src/t*.png'))
    for c in list(FADE) + list(QRNC):
        for m in MODES:
            for k in random.sample(range(n), 4 if m == 'PD120' else 10): J.append((m, k, c))
    return J

if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); os.makedirs(W + '/tmp', exist_ok=True)
    J = jobs(); print(len(J), 'pictures', flush=True)
    nj = int(sys.argv[1]) if len(sys.argv) > 1 else 4
    done = 0
    with ThreadPoolExecutor(nj) as ex:
        for _ in ex.map(job, J):
            done += 1
            if done % 100 == 0: print(done, flush=True)
    print('done', len(J), flush=True)
