#!/usr/bin/env python3
"""Training pairs: train/src/t<k>.png -> 2 random modes x 5 random conditions each -> train/data/<mode>/t<k>_<cond>.png (+ _clean)"""
import os, sys, random, glob, shutil, tempfile, subprocess
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen
W = gen.W
MODES = ['M2', 'S2', 'R36', 'R72', 'PD50', 'BW12', 'R24', 'M1', 'S1', 'BW8', 'PD120']
CONDS = ['snr0', 'snr3', 'snr5', 'snr8', 'snr10', 'snr13', 'snr18', 'snr25', 'snr35', 'qrnA', 'qrnB', 'qsb']
def job(args):
    k, mode, conds = args
    d = f'{W}/train2/data/{mode}'; os.makedirs(d, exist_ok=True)
    h = gen.mkhome(); t = tempfile.mkdtemp(dir=W + '/tmp')
    try:
        wav = f'{t}/c.wav'
        gen.run([gen.QSSTV, '--encode', f'{W}/train2/src/t{k:04d}.png', '--mode', mode, '--wav-out', wav], h)
        if not os.path.exists(f'{d}/t{k:04d}_clean.png'): gen.decode(wav, f'{d}/t{k:04d}_clean.png')
        for c in conds:
            out = f'{d}/t{k:04d}_{c}.png'
            if os.path.exists(out): continue
            nw = f'{t}/n.wav'
            gen.impair(wav, nw, c, 5000 + k, t)
            gen.decode(nw, out)
    finally:
        shutil.rmtree(h, ignore_errors=True); shutil.rmtree(t, ignore_errors=True)
if __name__ == '__main__':
    random.seed(12)
    n = len(glob.glob(f'{W}/train2/src/t*.png'))
    jobs = []
    for k in range(int(os.environ.get('NR_START', 0)), n):
        for m in random.sample(MODES, 2): jobs.append((k, m, random.sample(CONDS, 6)))
    nj = int(sys.argv[1]) if len(sys.argv) > 1 else 4
    with ThreadPoolExecutor(nj) as ex: list(ex.map(job, jobs))
    print('done', len(jobs))
