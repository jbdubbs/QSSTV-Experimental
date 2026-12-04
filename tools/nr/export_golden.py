#!/usr/bin/env python3
"""export_golden.py first.pt corr.pt IMAGE PREFIX [--crop W H]: golden files of the whole chain for tests/nr/nrtest.cpp
PREFIX.rgb (uint8 h*w*3), PREFIX.txt (w h sigma), and float32 h*w*3 (or h*w) files of every stage:
PREFIX.out (first network, unclipped, as before), .bil (bilateral of the clipped first output), .gate (h*w), .final (the chain's result).
With --conf MAP.png (a first network with the confidence input) also PREFIX.conf (uint8 h*w, the cropped map)."""
import sys, os, argparse
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pipeline
ap = argparse.ArgumentParser(); ap.add_argument('first'); ap.add_argument('corr'); ap.add_argument('image'); ap.add_argument('prefix')
ap.add_argument('--crop', nargs=2, type=int, default=[120, 96]); ap.add_argument('--conf', default='')
a = ap.parse_args()
x = np.asarray(Image.open(a.image).convert('RGB'))[:a.crop[1], :a.crop[0]]
xf = x.astype(np.float32) / 255
conf = np.ascontiguousarray(np.asarray(Image.open(a.conf).convert('L'))[:a.crop[1], :a.crop[0]]) if a.conf else None
if conf is not None: open(a.prefix + '.conf', 'wb').write(conf.tobytes())
s = pipeline.stages(xf, a.first, a.corr, conf)
raw = pipeline.run_net(a.first, xf, s['sigma'], conf).astype('<f4')
open(a.prefix + '.rgb', 'wb').write(x.tobytes())
open(a.prefix + '.txt', 'w').write(f'{x.shape[1]} {x.shape[0]} {s["sigma"]:.9g}\n')
for ext, arr in (('.out', raw), ('.bil', s['b']), ('.gate', s['g']), ('.final', s['out'])):
    open(a.prefix + ext, 'wb').write(np.ascontiguousarray(arr, '<f4').tobytes())
print(a.prefix, x.shape, 'sigma %.4f' % s['sigma'], 'gate open %.1f%%' % (100 * s['g'].mean()))
