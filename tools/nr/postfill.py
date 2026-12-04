"""postfill.py (issue #218): after the denoising chain, fill the rows the receiver did not trust at all (deep fades) from the denoised rows above and below.
w = how untrusted: the confidence averaged along the row (a 31-px wide box, so isolated specks do not count), 1 below t0, 0 above t1, smoothed
1.5 rows; per column, the value interpolated between the nearest rows with w = 0 within reach rows; out = w*fill + (1-w)*denoised."""
import numpy as np, cv2
def postfill(den, conf, t0=0.12, t1=0.35, reach=24):
    """only between trusted rows on both sides (not at the picture's top or bottom), never in rows that were not received (all 0),
    the fill softened over 3 px along the row against streaks of single columns"""
    c = cv2.blur(conf.astype(np.float32) / 255, (31, 3))
    w = np.clip((t1 - c) / (t1 - t0), 0, 1); w = cv2.GaussianBlur(w, (0, 0), 1.5)
    received = conf.max(1) > 0
    w[~received] = 0
    H, W = w.shape; good = w < 0.02
    idx = np.arange(H)[:, None].repeat(W, 1)
    up = np.maximum.accumulate(np.where(good, idx, -1), axis=0)
    dn = np.flip(np.minimum.accumulate(np.flip(np.where(good, idx, H), 0), axis=0), 0)
    cols = np.arange(W)[None, :].repeat(H, 0)
    a, b = up, dn; ha = (a >= 0) & (idx - a <= reach); hb = (b < H) & (b - idx <= reach)
    A = den[np.clip(a, 0, H - 1), cols]; B = den[np.clip(b, 0, H - 1), cols]
    t = np.where(ha & hb, (idx - a) / np.maximum(b - a, 1), np.where(ha, 0.0, 1.0))[..., None]
    fill = (1 - t) * A + t * B
    fill = cv2.blur(fill.astype(np.float32), (3, 1))
    both = ha & hb & received[:, None]
    ok = both[..., None]
    ww = (w * both)[..., None]
    return np.where(ok, ww * fill + (1 - ww) * den, den).astype(np.float32), float(((w > 0.5) & both).mean())
