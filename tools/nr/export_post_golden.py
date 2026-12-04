#!/usr/bin/env python3
"""export_post_golden.py first.pt corr.pt IMAGE MAP PREFIX --crop X Y W H: golden files of the stages after the chain (postfill.py) for tests/nr/nrtest.cpp.
The chain runs on the whole picture; of the crop it writes PREFIX.pre (the chain's result before the post stages, rounded to 8 bits: the input of
the test, uint8 h*w*3), PREFIX.rgb (the received picture, uint8 h*w*3), PREFIX.conf (uint8 h*w), PREFIX.txt (w h), and the results of
postfill.fill, then flat_clean, then neutral as uint16 h*w*3 (value * 65535, rounded): PREFIX.fill, PREFIX.flat, PREFIX.final."""
import sys, os, argparse
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pipeline, postfill
ap = argparse.ArgumentParser(); ap.add_argument('first'); ap.add_argument('corr'); ap.add_argument('image'); ap.add_argument('map'); ap.add_argument('prefix')
ap.add_argument('--crop', nargs=4, type=int, required=True, metavar=('X', 'Y', 'W', 'H'))
a = ap.parse_args()
x = np.asarray(Image.open(a.image).convert('RGB')).astype(np.float32) / 255
conf = np.asarray(Image.open(a.map).convert('L'))
pre = pipeline.stages(x, a.first, a.corr, conf)['pre']
X, Y, W, H = a.crop
p8 = np.ascontiguousarray(np.round(np.clip(pre[Y:Y + H, X:X + W], 0, 1) * 255).astype(np.uint8))
rx8 = np.ascontiguousarray(np.round(x[Y:Y + H, X:X + W] * 255).astype(np.uint8))
c = np.ascontiguousarray(conf[Y:Y + H, X:X + W])
p = p8.astype(np.float32) / 255; rx = rx8.astype(np.float32) / 255
f, ff = postfill.fill(p, c); fl, fc = postfill.flat_clean(f, c); fin, fn = postfill.neutral(fl, rx)
u16 = lambda v: np.ascontiguousarray(np.round(np.clip(v, 0, 1) * 65535).astype('<u2')).tobytes()
for ext, data in (('.pre', p8.tobytes()), ('.rgb', rx8.tobytes()), ('.conf', c.tobytes()), ('.fill', u16(f)), ('.flat', u16(fl)), ('.final', u16(fin))):
    open(a.prefix + ext, 'wb').write(data)
open(a.prefix + '.txt', 'w').write(f'{W} {H}\n')
print(a.prefix, (H, W), 'filled %.1f%%, cleaned %.1f%%, neutral %.1f%%' % (100 * ff, 100 * fc, 100 * fn))
