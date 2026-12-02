import sys, csv, collections, numpy as np
rows = []
for f in sys.argv[1:]: rows += list(csv.DictReader(open(f)))
d = collections.defaultdict(lambda: collections.defaultdict(list))
for r in rows:
    k = (r['method'], r['param'])
    for m in ('psnr', 'epsnr', 'sharp'):
        v = float(r[m])
        if v == v: d[k][m].append(v)
    d[k]['key'] = d[k].get('key', [])
print('%-22s %-6s %8s %8s %8s' % ('method', 'param', 'PSNR', 'edgePSNR', 'sharp'))
for k in sorted(d, key=lambda k: -np.mean(d[k]['epsnr'])):
    print('%-22s %-6s %8.2f %8.2f %8.3f' % (k[0], k[1], np.mean(d[k]['psnr']), np.mean(d[k]['epsnr']), np.mean(d[k]['sharp'])))
