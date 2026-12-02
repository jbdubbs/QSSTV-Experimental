#!/usr/bin/env python3
"""Make the synthetic ground-truth set: photo -> our transmitter -> band-limited noise at SNR -> our receiver.

data/<mode>/p<i>_clean.png is the decode of the clean transmission (ground truth for scoring: it carries the mode's own resolution loss),
data/<mode>/p<i>_snr<dB>.png the decode of the noisy one (same noise seed per picture and SNR, so every method sees the same input).
Usage: gen.py [--modes M2,S2,...] [--pics 0,1,..] [--snrs 5,8,...] [--jobs N]
"""
import argparse, os, subprocess, sys, shutil, tempfile, glob
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: src/, data/, train2/, models/, results/ (default: where you run the script)
QSSTV = os.environ.get('NR_QSSTV', REPO + '/build-cmake/qsstv-experimental')
IMPAIR = REPO + '/tests/slant/sweep/impair.py'
ENV0 = dict(os.environ, QT_QPA_PLATFORM='offscreen')

def run(cmd, home, env_extra=None):
    env = dict(ENV0, HOME=home, XDG_CONFIG_HOME=home + '/.config', XDG_DATA_HOME=home + '/.local/share')
    if env_extra: env.update(env_extra)
    return subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

def mkhome():
    h = tempfile.mkdtemp(dir=W + '/tmp')
    os.makedirs(h + '/.config/qsstv-experimental')
    open(h + '/.config/qsstv-experimental/qsstv-experimental.conf', 'w').write(
        '[RX]\nautoSave=true\nautoSlantAdjust=true\nminCompletion=0\nsensitivity=1\nsstvModeIndexRx=0\n')
    return h

def decode(wav, out):
    h = mkhome(); o = tempfile.mkdtemp(dir=W + '/tmp')
    try:
        run([QSSTV, '--batch', '--min-complete', '0', '-o', o, wav], h)
        f = sorted(glob.glob(o + '/*.png'))
        if f: shutil.copy(f[0], out)
        else: print('NO PICTURE', wav, file=sys.stderr)
    finally:
        shutil.rmtree(h, ignore_errors=True); shutil.rmtree(o, ignore_errors=True)

# conditions: snr<dB> = band-limited Gaussian noise; qrn<name> = AWGN + QRN crackle; qsb = AWGN + 15 dB fading every 4 s
COND = {'qrnA': (13, 3.0, 4.0), 'qrnB': (8, 8.0, 5.0)}   # snr dB, bursts/s, amplitude (x RMS)
def impair(wav, nw, c, seed, t):
    if c.startswith('snr') and int(c[3:]) >= 35:
        subprocess.run([sys.executable, IMPAIR, wav, nw, '--snr', c[3:], '--seed', str(seed)], check=True)
    elif c.startswith('snr'):
        subprocess.run([sys.executable, IMPAIR, wav, nw, '--snr', c[3:], '--seed', str(seed)], check=True)
    elif c in COND:
        snr, rate, amp = COND[c]
        subprocess.run([sys.executable, IMPAIR, wav, t + '/q.wav', '--snr', str(snr), '--seed', str(seed)], check=True)
        subprocess.run([sys.executable, W + '/scripts/qrn.py', t + '/q.wav', nw, '--rate', str(rate), '--amp', str(amp), '--seed', str(seed)], check=True)
    elif c == 'qsb':
        subprocess.run([sys.executable, IMPAIR, wav, nw, '--snr', '15', '--seed', str(seed), '--qsb', '4', '15'], check=True)

def job(mode, pic, snrs):
    d = f'{W}/data/{mode}'; os.makedirs(d, exist_ok=True)
    h = mkhome(); t = tempfile.mkdtemp(dir=W + '/tmp')
    try:
        wav = f'{t}/c.wav'
        run([QSSTV, '--encode', f'{W}/src/p{pic}.png', '--mode', mode, '--wav-out', wav], h)
        if not os.path.exists(f'{d}/p{pic}_clean.png'): decode(wav, f'{d}/p{pic}_clean.png')
        for s in snrs:
            out = f'{d}/p{pic}_{s}.png'
            if os.path.exists(out): continue
            nw = f'{t}/n{s}.wav'
            impair(wav, nw, s, 100 + pic, t)
            decode(nw, out)
        print('done', mode, pic, flush=True)
    finally:
        shutil.rmtree(h, ignore_errors=True); shutil.rmtree(t, ignore_errors=True)

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--modes', default='M2,S2,R36,R72,PD50,BW12')
    ap.add_argument('--pics', default='0,1,2,3,4,5')
    ap.add_argument('--snrs', default='snr0,snr3,snr5,snr8,snr10,snr13,snr18,snr25,qrnA,qrnB,qsb')
    ap.add_argument('--jobs', type=int, default=4)
    a = ap.parse_args()
    os.makedirs(W + '/tmp', exist_ok=True)
    snrs = a.snrs.split(',')
    js = [(m, int(p)) for m in a.modes.split(',') for p in a.pics.split(',')]
    with ThreadPoolExecutor(a.jobs) as ex:
        list(ex.map(lambda mp: job(mp[0], mp[1], snrs), js))
