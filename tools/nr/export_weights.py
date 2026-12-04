#!/usr/bin/env python3
"""export_weights.py model.pt out_weights.bin [--golden DIR_IMG out_golden_prefix]

Writes the weights of the Tiny U-Net (tiny.py) in the flat format src/nr/nrnet.cpp reads:
  'QNR1' | uint32 version | uint32 c0 | uint32 c1 | uint32 c2 | float32 data...
version 1 = 4 input planes (RGB, sigma), 2 = 5 (RGB, sigma, the receiver's confidence map; issue #218), taken from the model.
data = for each conv in order e0.0 e0.2 d1.0 d1.2 d2.0 d2.2 d2.4 u1.0 u0.0 u0.2: weight [out][in][3][3] then bias [out], little endian.
With --golden IMAGE PREFIX it also writes PREFIX.rgb (uint8 w*h*3), PREFIX.out (float32 w*h*3, the PyTorch result) and PREFIX.txt (w h sigma),
cropped to --crop W H (default 120 x 96) so that the C++ test stays small."""
import sys, struct, argparse
import numpy as np, torch
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import tiny
ap = argparse.ArgumentParser()
ap.add_argument('model'); ap.add_argument('out'); ap.add_argument('--golden', nargs=2, metavar=('IMAGE', 'PREFIX'))
ap.add_argument('--width', default='16,32,48'); ap.add_argument('--crop', nargs=2, type=int, default=[120, 96])
a = ap.parse_args()
c = tuple(int(v) for v in a.width.split(','))
sd0 = torch.load(a.model, map_location='cpu', weights_only=True); conf_in = sd0['e0.0.weight'].shape[1] == 5
net = tiny.Tiny(c, conf_in=conf_in); net.load_state_dict(sd0); net.eval()
order = ['e0.0', 'e0.2', 'd1.0', 'd1.2', 'd2.0', 'd2.2', 'd2.4', 'u1.0', 'u0.0', 'u0.2']
sd = net.state_dict()
with open(a.out, 'wb') as f:
    f.write(b'QNR1' + struct.pack('<IIII', 2 if conf_in else 1, *c))
    n = 0
    for k in order:
        for part in ('weight', 'bias'):
            t = sd[f'{k}.{part}'].numpy().astype('<f4'); f.write(t.tobytes()); n += t.size
print('wrote', a.out, n, 'floats', 16 + 4 * n, 'bytes')
if a.golden:
    from PIL import Image
    img, pre = a.golden
    x = np.asarray(Image.open(img).convert('RGB'))[:a.crop[1], :a.crop[0]]
    xf = x.astype(np.float32) / 255
    sig = tiny.noise_level(xf)
    t = torch.from_numpy(xf).permute(2, 0, 1)[None]
    h, w = t.shape[-2:]
    t = torch.nn.functional.pad(t, (0, (-w) % 4, 0, (-h) % 4), mode='reflect')     # as tiny.denoise does; nrnet.cpp pads the same way
    with torch.no_grad(): y = net(t, torch.tensor([sig]))[0, :, :h, :w].permute(1, 2, 0).numpy().astype('<f4')
    open(pre + '.rgb', 'wb').write(x.tobytes()); open(pre + '.out', 'wb').write(y.tobytes())
    open(pre + '.txt', 'w').write(f'{x.shape[1]} {x.shape[0]} {sig:.9g}\n')
    print('golden', x.shape, 'sigma', sig)
