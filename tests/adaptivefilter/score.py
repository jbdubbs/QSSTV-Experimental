#!/usr/bin/env python3
"""score.py IMAGE TRUTH : luma PSNR (dB) of a decoded picture against the picture that was sent, the 4 columns at each side left out"""
import sys, numpy as np
from PIL import Image
im=Image.open(sys.argv[1]).convert('RGB'); t=Image.open(sys.argv[2]).convert('RGB')
if im.size!=t.size: t=t.resize(im.size,Image.BOX)
Y=lambda x: np.asarray(x.convert('YCbCr')).astype(float)[...,0][:,4:-4]
print('%.2f'%(10*np.log10(255.0**2/np.mean((Y(im)-Y(t))**2))))
