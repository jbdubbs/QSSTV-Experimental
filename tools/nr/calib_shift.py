"""Per mode: the horizontal sub-pixel offset that makes the transmitted picture (resampled to the mode's size) line up best with its clean decode.
Writes shifts.json {mode: dx}. dx is the box offset used by PIL's resize: target(x) = source(x*scale + dx)."""
import glob, json, os, sys, numpy as np, cv2
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bench_edge import lum, grad
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: src/, data/, train2/, models/, results/ (default: where you run the script)
def target(srcpath, size, dx):
    s = Image.open(srcpath).convert('RGB')
    arr = np.asarray(s); pad = 8
    padded = Image.fromarray(np.pad(arr, ((0, 0), (pad, pad), (0, 0)), mode='reflect'))
    sx = s.size[0] / size[0]
    box = (pad + dx * sx, 0, pad + dx * sx + s.size[0], s.size[1])
    return padded.resize(size, Image.LANCZOS, box=box)
def L(img): return lum(np.asarray(img.convert('RGB'), np.float32) / 255)
if __name__ == '__main__':
    out = {}
    for mode in sorted(os.listdir(f'{W}/train2/data')):
        files = sorted(glob.glob(f'{W}/train2/data/{mode}/t03*_clean.png'))[:30] + sorted(glob.glob(f'{W}/train2/data/{mode}/t02[5-9]*_clean.png'))[:20]   # graphics: strong edges
        files = files[:40]
        if not files: continue
        best = []
        grid = np.arange(-1.0, 1.0001, 0.05)
        score = np.zeros(len(grid))
        for f in files:
            k = os.path.basename(f)[:5]
            dec = Image.open(f); dl = L(dec); g = grad(dl); m = cv2.dilate((g > 0.25).astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
            if m.sum() < 200: continue
            for i, dx in enumerate(grid):
                t = L(target(f'{W}/train2/src/{k}.png', dec.size, dx))
                score[i] += np.mean(((t - dl) ** 2)[m])
        i = int(np.argmin(score)); out[mode] = float(grid[i])
        print(mode, 'best dx %.2f' % grid[i], 'edge mse %.5f (dx 0: %.5f)' % (score[i] / len(files), score[20] / len(files)))
    json.dump(out, open(os.path.join(W, 'shifts.json'), 'w'), indent=1)
