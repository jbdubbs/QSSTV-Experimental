#!/usr/bin/env python3
"""summ.py results/*.csv [--mode M2]  -> per method: PSNR gain over the unfiltered picture, per condition, best parameter per condition and one global parameter"""
import sys, csv, collections, argparse
import numpy as np
ap = argparse.ArgumentParser(); ap.add_argument('files', nargs='+'); ap.add_argument('--mode', default=None); ap.add_argument('--metric', default='psnr')
ap.add_argument('--conds', default='snr0,snr3,snr5,snr8,snr10,snr13,snr18,snr25,qrnA,qrnB,qsb')
a = ap.parse_args()
rows = []
for f in a.files: rows += list(csv.DictReader(open(f)))
if a.mode: rows = [r for r in rows if r['mode'] == a.mode]
conds = a.conds.split(',')
d = collections.defaultdict(list)   # (method,param,cond) -> [values]
base = collections.defaultdict(list)
ms = collections.defaultdict(list)
for r in rows:
    d[(r['method'], r['param'], r['cond'])].append(float(r[a.metric]))
    ms[(r['method'], r['param'])].append(float(r['ms']))
    if r['method'] == 'none': base[r['cond']].append(float(r[a.metric]))
b = {c: np.mean(base[c]) for c in conds if base[c]}
meths = sorted({(m, p) for m, p, c in d})
# global parameter per method: the one with the best mean gain over all conditions
print('PSNR dB gain over unfiltered, mean over pictures (', a.mode or 'all modes', ')   baseline dB:', ' '.join(f'{c}={b[c]:.1f}' for c in conds if c in b))
print(f"{'method':16s}{'param':10s}" + ''.join(f'{c:>7s}' for c in conds) + f"{'mean':>7s}{'ms':>8s}")
best = {}
for m, p in meths:
    g = [np.mean(d[(m, p, c)]) - b[c] if d.get((m, p, c)) and c in b else np.nan for c in conds]
    best.setdefault(m, []).append((np.nanmean(g), p, g))
for m in best:
    bs = sorted(best[m], key=lambda t: -t[0])
    mean, p, g = bs[0]
    print(f'{m:16s}{p:10s}' + ''.join(f'{x:7.2f}' for x in g) + f'{mean:7.2f}{np.mean(ms[(m,p)]):8.0f}')
