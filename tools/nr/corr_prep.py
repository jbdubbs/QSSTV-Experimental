"""inputs of the correction stage: b = bilateral(A(x)) for a heavy-noise-weighted sample of train2 pairs -> corr/<mode>_<t>_<cond>_B.png + corr/index.json (sigma of x, src path)"""
import sys, os, glob, json, random
import numpy as np, torch, cv2
from multiprocessing import Pool
from PIL import Image
cv2.setNumThreads(1); torch.set_num_threads(1)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tiny, corr
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: train2/, distill/, corr/, models/ (default: where you run the script)
CW = {'snr0': 2, 'snr3': 2, 'snr5': 2, 'snr8': 1.5, 'snr10': 1, 'snr13': 1, 'snr18': .5, 'snr25': .3, 'snr35': .3, 'qrnA': 1, 'qrnB': 2, 'qsb': 1.5}
def load(p): return np.asarray(Image.open(p).convert('RGB'), np.float32) / 255
def work(f):
    mode = f.split('/')[-2]; b0 = os.path.basename(f)[:-4]; t = b0.split('_')[0]
    o = f'{W}/corr/{mode}_{b0}_B.png'; src = f'{W}/train2/data/{mode}/{t}_src.png'
    x = load(f); s = tiny.noise_level(x)
    if not os.path.exists(o):
        b = corr.bil(tiny.denoise(x, W + '/models/dist_A_16_32_48.pt', c=(16, 32, 48), sigma_in=True))
        Image.fromarray((np.clip(b, 0, 1) * 255 + .5).astype(np.uint8)).save(o)
    return o, src, s
if __name__ == '__main__':
    os.makedirs(f'{W}/corr', exist_ok=True); random.seed(11)
    fs = []
    for f in sorted(glob.glob(f'{W}/train2/data/*/t*_*.png')):
        c = f[:-4].rsplit('_', 1)[1]
        if c not in CW: continue
        if not os.path.exists(f[:f.rfind('_')] + '_src.png'): continue
        if f.split('/')[-2] == 'PD120' and random.random() < 0.85: continue
        if random.random() < CW[c] / 2 * 0.6: fs.append(f)
    print(len(fs), 'pictures', flush=True)
    with Pool(3) as p: idx = p.map(work, fs, chunksize=8)
    json.dump(idx, open(f'{W}/corr/index.json', 'w')); print('done', len(idx))
