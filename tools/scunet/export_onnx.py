#!/usr/bin/env python3
"""Export the SCUNet blind color denoiser to ONNX as a fixed 256x256 tile model (scunet256.onnx), the model of the SCUNet module (issue #236).

    python3 export_onnx.py [out.onnx]

Needs torch, deepinv and onnx. The weights `scunet_color_real_psnr` (Kai Zhang et al., Apache 2.0, https://github.com/cszn/SCUNet) are downloaded
by deepinv the first time. The tile size is fixed because the window attention of SCUNet builds its masks for one resolution; the helper
(qsstv-scunet.cpp) cuts a picture into overlapping tiles. The result is checked against torch on random input (max difference ~1e-6).
"""
import sys
import numpy as np
import torch
import deepinv as dinv

T = 256
out = sys.argv[1] if len(sys.argv) > 1 else 'scunet256.onnx'
net = dinv.models.SCUNet(in_nc=3, pretrained='download', input_resolution=T).eval()
x = torch.rand(1, 3, T, T)
with torch.no_grad():
    ref = net(x).numpy()
torch.onnx.export(net, (x,), out, input_names=['x'], output_names=['y'], opset_version=17, dynamo=False)
import onnxruntime as ort
y = ort.InferenceSession(out, providers=['CPUExecutionProvider']).run(None, {'x': x.numpy()})[0]
d = float(np.abs(ref - y).max())
print('exported %s, max difference to torch %.2e' % (out, d))
sys.exit(0 if d < 1e-3 else 1)
