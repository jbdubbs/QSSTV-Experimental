#!/usr/bin/env python3
"""Our AFSK receiver (the program's input filter + src/aprs/afskrx) against Direwolf's atest on generated audio (gen.py).
   compare.py [--count N] [--only 1200|300] [--ours PATH] [--keep DIR]
Prints the percentage of the packets in each file that each receiver decodes."""
import argparse, os, re, subprocess, sys, tempfile, concurrent.futures as cf

HERE = os.path.dirname(os.path.abspath(__file__))

S1200 = [('clean', []), ('SNR 20', ['--snr', '20']), ('SNR 17', ['--snr', '17']), ('SNR 14', ['--snr', '14']), ('SNR 12', ['--snr', '12']),
         ('SNR 10', ['--snr', '10']),
         ('tilt 6 dB (SNR 20)', ['--snr', '20', '--tilt', '6']), ('tilt 12 dB (SNR 20)', ['--snr', '20', '--tilt', '12']),
         ('tilt -6 dB (SNR 20)', ['--snr', '20', '--tilt', '-6']),
         ('offset +60 (SNR 20)', ['--snr', '20', '--offset', '60']), ('offset -60 (SNR 20)', ['--snr', '20', '--offset', '-60']),
         ('clock +1.5% (SNR 20)', ['--snr', '20', '--clock', '1.5']), ('clock -1.5% (SNR 20)', ['--snr', '20', '--clock', '-1.5']),
         ('fade 10 dB (SNR 20)', ['--snr', '20', '--fade', '10']),
         ('mixed: SNR 14, tilt 6, +30 Hz, clock 1%', ['--snr', '14', '--tilt', '6', '--offset', '30', '--clock', '1'])]
S300 = [('clean', []), ('SNR 14', ['--snr', '14']), ('SNR 11', ['--snr', '11']), ('SNR 8', ['--snr', '8']), ('SNR 5', ['--snr', '5']),
        ('tilt 6 dB (SNR 14)', ['--snr', '14', '--tilt', '6']), ('tilt -6 dB (SNR 14)', ['--snr', '14', '--tilt', '-6']),
        ('offset +100 (SNR 14)', ['--snr', '14', '--offset', '100']), ('offset -100 (SNR 14)', ['--snr', '14', '--offset', '-100']),
        ('clock +1.5% (SNR 14)', ['--snr', '14', '--clock', '1.5']), ('clock -1.5% (SNR 14)', ['--snr', '14', '--clock', '-1.5']),
        ('fade 15 dB (SNR 14)', ['--snr', '14', '--fade', '15']),
        ('mixed: SNR 10, tilt 6, +50 Hz, clock 1%', ['--snr', '10', '--tilt', '6', '--offset', '50', '--clock', '1'])]

def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True).stdout

def ours(exe, baud, wav, extra=()):
    out = subprocess.run([exe, '--baud', str(baud), *extra, wav], capture_output=True, text=True).stdout
    return len({l.split()[1] for l in out.splitlines() if len(l.split()) == 2})

def dw(baud, wav, extra=()):
    out = run(['atest', '-B', str(baud), *extra, wav])
    out = re.sub(r'\x1b\[[0-9;]*[mJ]', '', out)
    return len(re.findall(r'^DECODED\[', out, re.M))

def one(args):
    baud, name, opts, count, exe, keep = args
    base = os.path.join(keep, '%d-%s' % (baud, re.sub(r'\W+', '_', name.replace('+', 'plus').replace('-', 'minus'))))   # the signs tell the scenarios apart
    subprocess.run([sys.executable, os.path.join(HERE, 'gen.py'), base, '--baud', str(baud), '--count', str(count), *opts], check=True)
    wav = base + '.wav'
    res = {'ours': ours(exe, baud, wav), 'ours, no input filter': ours(exe, baud, wav, ['--front', 'none']),
           'Direwolf': dw(baud, wav), 'Direwolf -F 1': dw(baud, wav, ['-F', '1'])}
    return baud, name, res

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--count', type=int, default=100); ap.add_argument('--only', type=int)
    ap.add_argument('--ours', default=os.environ.get('OURDEC', 'ourdec')); ap.add_argument('--keep')
    a = ap.parse_args()
    keep = a.keep or tempfile.mkdtemp()
    os.makedirs(keep, exist_ok=True)
    jobs = [(1200, n, o, a.count, a.ours, keep) for n, o in S1200 if a.only in (None, 1200)] + [(300, n, o, a.count, a.ours, keep) for n, o in S300 if a.only in (None, 300)]
    with cf.ThreadPoolExecutor(4) as ex:
        results = list(ex.map(one, jobs))
    cols = ['ours', 'ours, no input filter', 'Direwolf', 'Direwolf -F 1']
    for baud in (1200, 300):
        rows = [r for r in results if r[0] == baud]
        if not rows: continue
        print('\n%d baud, %d packets per file (percent decoded)' % (baud, a.count))
        print('%-42s' % '' + ''.join('%24s' % c for c in cols))
        for _, name, res in rows:
            print('%-42s' % name + ''.join('%23.0f%%' % (100.0 * res[c] / a.count) for c in cols))
main()
