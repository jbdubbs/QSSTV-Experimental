"""pipeline.py: the Python reference of the noise reduction chain the program runs (src/nr/nrpost.cpp):
  a = first network (Tiny 16/32/48, trained with SCUNet outputs as targets: train_distill.py), clipped to 0..1
  b = cv2.bilateralFilter(a, -1, 0.10, 6)
  g = gate2.gate(b)                          strict edge gate
  c = correction network (Tiny 16/32/48 on b, trained on own pairs against the transmitted picture: train_corr2.py)
  out = clip(b + g * (c - b))
  then postfill.postfill(out, map, x): with a confidence map the rows the receiver trusted much less than the rows around them are filled from
  those rows and flat areas it barely trusted are smoothed; always: a faint tint of nearly white areas is taken out (postfill.py)
Both networks get the noise level of the received picture x. A first network with 5 input planes also gets the receiver's confidence map
(issue #218: the .confidence/<name>.png the program saves with a received picture; none = all 1).
  python3 pipeline.py first.pt corr.pt in.png out.png [confidence.png]"""
import sys, os
import numpy as np, torch, torch.nn.functional as F, cv2
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tiny, gate2, postfill
SPACE, COLOR = 6, 0.10
_nets = {}
def _net(path):
    if path not in _nets:
        sd = torch.load(path, map_location='cpu', weights_only=True)
        m = tiny.Tiny((16, 32, 48), conf_in=sd['e0.0.weight'].shape[1] == 5); m.load_state_dict(sd); _nets[path] = m.eval()
    return _nets[path]
def run_net(path, x, sig, conf=None):
    """conf: HxW uint8 0..255 (or float 0..1) for a network that takes it, None = all 1"""
    t = torch.from_numpy(np.ascontiguousarray(x)).permute(2, 0, 1)[None].float(); h, w = t.shape[-2:]
    pw, ph = (-w) % 4, (-h) % 4
    t = F.pad(t, (0, pw, 0, ph), mode='reflect')
    m = _net(path); ct = None
    if m.conf_in:
        c = np.ones((h, w), np.float32) if conf is None else (conf.astype(np.float32) / 255 if conf.dtype == np.uint8 else conf.astype(np.float32))
        ct = F.pad(torch.from_numpy(np.ascontiguousarray(c))[None, None], (0, pw, 0, ph), mode='reflect')
    with torch.no_grad(): y = m(t, torch.tensor([sig]), ct)
    return y[0, :, :h, :w].permute(1, 2, 0).numpy()
def stages(x, first, corr, conf=None):
    """x float32 HxWx3 0..1 (conf: the confidence map, see run_net) -> dict of the intermediate pictures and the result"""
    sig = tiny.noise_level(x)
    a = np.clip(run_net(first, x, sig, conf), 0, 1).astype(np.float32)
    b = cv2.bilateralFilter(a, -1, COLOR, SPACE)
    g = gate2.gate(b)
    c = run_net(corr, b, sig)
    out = np.clip(b + g[..., None] * (c - b), 0, 1).astype(np.float32)
    pre = out
    out = postfill.postfill(pre, conf, x)
    return dict(sigma=sig, a=a, b=b, g=g, c=c, pre=pre, out=out)
def denoise(x, first, corr, conf=None): return stages(x, first, corr, conf)['out']
if __name__ == '__main__':
    from PIL import Image
    x = np.asarray(Image.open(sys.argv[3]).convert('RGB'), np.float32) / 255
    conf = np.asarray(Image.open(sys.argv[5]).convert('L')) if len(sys.argv) > 5 else None
    y = denoise(x, sys.argv[1], sys.argv[2], conf)
    Image.fromarray((y * 255 + .5).astype(np.uint8)).save(sys.argv[4])
