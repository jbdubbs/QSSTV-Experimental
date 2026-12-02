"""For every clean decode: <name>_src.png = the transmitted picture resampled to the decode's size and lined up with it (shifts.json): the sharp target."""
import glob, json, os, sys
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from calib_shift import target, W
sh = json.load(open(os.path.join(W, 'shifts.json')))
n = 0
for mode, dx in sh.items():
    for f in glob.glob(f'{W}/train2/data/{mode}/t*_clean.png'):
        k = os.path.basename(f)[:5]; out = f[:-10] + '_src.png'
        if os.path.exists(out) or not os.path.exists(f'{W}/train2/src/{k}.png'): continue
        target(f'{W}/train2/src/{k}.png', Image.open(f).size, dx).save(out); n += 1
    for f in glob.glob(f'{W}/data/{mode}/p*_clean.png'):
        p = os.path.basename(f).split('_')[0]; out = f[:-10] + '_src.png'
        if os.path.exists(out): continue
        target(f'{W}/src/{p}.png', Image.open(f).size, dx).save(out); n += 1
print(n, 'targets')
