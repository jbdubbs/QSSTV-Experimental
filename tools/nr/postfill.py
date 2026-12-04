"""postfill.py (issue #218): after the denoising chain, with the receiver's confidence map (HxW uint8 0..255) and the received picture.
The Python reference of nr::fillFades, nr::flatClean and nr::neutralFix (src/nr/nrpost.cpp); postfill() runs the three.

fill: rows the receiver trusted much less than the rows around them are filled from the trusted rows above and below.
  wr (thin lines, relative): the confidence averaged only ALONG the row (15 px), against the median of the same column in rows y-16..y-2 and y+2..y+16;
     ratio 0.75 -> 0, 0.45 -> 1, only where the confidence is below 0.70, and only where the denoised picture itself shows a line there
     (line_evidence: the row differs from the rows 1 or 2 above and below while those agree with each other), except near the upright strokes
     of letters (text protection); smoothed (Gaussian 2.0 along the row, 0.7 across).
  wa (deep fades, absolute, as the first version): confidence averaged over 31 x 3 px, 0.35 -> 0, 0.12 -> 1, Gaussian 1.5.
  w = max(wr, wa); per column the value is interpolated between the nearest pixels with w < 0.02 above and below, both within 24 rows, softened
  over 3 px along the row; out = w*fill + (1-w)*in. Never at the top or bottom of the picture and never in rows not received (confidence 0 all along).
flat_clean: where the receiver had little confidence (31 x 9 average, 0.75 -> 0, 0.35 -> 1) and the picture is flat (std of the luma over 7 x 7
  0.07 -> 0, 0.03 -> 1), a second bilateral filter with a wide color tolerance (0.25, space 8) takes away the specks; edges stay. Not in rows not received.
neutral: where the received picture and the result are both nearly neutral (chroma of the 61 x 61 average under 0.03, none above 0.07) and bright
  (luma of the result 0.75 -> 0, 0.85 -> 1), the result's average chroma is moved to the received picture's (the first network can tint white
  a faint pink) and weak chroma there (0.02 -> 0 kept, 0.06 -> all kept) fades out. Luma is unchanged."""
import numpy as np, cv2

REACH = 24

def line_evidence(den, along=15, k_lo=0.02, k_hi=0.06, text_protect=0.15, gx_text=0.20):
    """how much each pixel looks like part of a horizontal line artifact: it differs from the rows k above and below (k = 1, 2) in the same way
    while those agree (an edge between two areas scores 0); mean over RGB, averaged along the row. Near the upright strokes of letters
    (density of |Sobel x| of the luma > gx_text over 15 x 9) the horizontal structure is probably real and the evidence fades out."""
    H = den.shape[0]; best = np.zeros(den.shape[:2], np.float32)
    for k in (1, 2):
        pad = np.pad(den, ((k, k), (0, 0), (0, 0)), mode='edge')
        a, b = pad[:H], pad[2 * k:]
        s_ = np.abs(den - (a + b) / 2) - 0.5 * np.abs(a - b)
        s_ = np.maximum(s_, 0).mean(2)
        best = np.maximum(best, cv2.blur(s_, (along, 1)))
    e = np.clip((best - k_lo) / (k_hi - k_lo), 0, 1)
    Y = cv2.cvtColor(np.clip(den, 0, 1).astype(np.float32), cv2.COLOR_RGB2GRAY)
    gx = np.abs(cv2.Sobel(Y, cv2.CV_32F, 1, 0, ksize=3)) / 4
    dens = cv2.blur((gx > gx_text).astype(np.float32), (15, 9))
    return e * np.clip(1 - dens / text_protect, 0, 1)

def weights(conf, image, along=15, R=16, lo=0.45, hi=0.75, cap=0.70, t0=0.12, t1=0.35):
    c = cv2.blur(conf.astype(np.float32) / 255, (along, 1))
    H = c.shape[0]
    pad = np.pad(c, ((R, R), (0, 0)), mode='reflect')
    ref = np.median(np.stack([pad[R + k:R + k + H] for k in list(range(-R, -1)) + list(range(2, R + 1))], 0), 0)
    ratio = c / np.maximum(ref, 1e-3)
    wr = np.clip((hi - ratio) / (hi - lo), 0, 1) * (c < cap) * image
    wr = cv2.GaussianBlur(wr, (0, 0), sigmaX=2.0, sigmaY=0.7)
    ca = cv2.blur(conf.astype(np.float32) / 255, (31, 3))
    wa = cv2.GaussianBlur(np.clip((t1 - ca) / (t1 - t0), 0, 1), (0, 0), 1.5)
    return np.maximum(wr, wa)

def fill(den, conf):
    """-> (filled picture, fraction of the pixels mostly filled)"""
    w = weights(conf, line_evidence(den))
    received = conf.max(1) > 0
    w[~received] = 0
    H, W = w.shape; good = w < 0.02
    idx = np.arange(H)[:, None].repeat(W, 1); cols = np.arange(W)[None, :].repeat(H, 0)
    up = np.maximum.accumulate(np.where(good, idx, -1), axis=0)
    dn = np.flip(np.minimum.accumulate(np.flip(np.where(good, idx, H), 0), axis=0), 0)
    ha = (up >= 0) & (idx - up <= REACH); hb = (dn < H) & (dn - idx <= REACH)
    A = den[np.clip(up, 0, H - 1), cols]; B = den[np.clip(dn, 0, H - 1), cols]
    t = np.where(ha & hb, (idx - up) / np.maximum(dn - up, 1), 0.0)[..., None]
    f = cv2.blur(((1 - t) * A + t * B).astype(np.float32), (3, 1))
    both = ha & hb & received[:, None]
    ww = (w * both)[..., None]
    return np.where(both[..., None], ww * f + (1 - ww) * den, den).astype(np.float32), float(((w > 0.5) & both).mean())

def flat_clean(den, conf, sc=0.25, ss=8, std_lo=0.03, std_hi=0.07, c_lo=0.35, c_hi=0.75):
    Y = cv2.cvtColor(np.clip(den, 0, 1).astype(np.float32), cv2.COLOR_RGB2GRAY)
    m = cv2.blur(Y, (7, 7)); sd = np.sqrt(np.maximum(cv2.blur(Y * Y, (7, 7)) - m * m, 0))
    flat = np.clip((std_hi - sd) / (std_hi - std_lo), 0, 1)
    c = cv2.blur(conf.astype(np.float32) / 255, (31, 9))
    low = np.clip((c_hi - c) / (c_hi - c_lo), 0, 1)
    wgt = cv2.GaussianBlur(flat * low, (0, 0), 2.0)
    wgt[~(conf.max(1) > 0)] = 0
    wgt = wgt[..., None]
    b = cv2.bilateralFilter(den.astype(np.float32), -1, sc, ss)
    return (wgt * b + (1 - wgt) * den).astype(np.float32), float((wgt > 0.5).mean())

def neutral(out, rx, size=61, n0=0.03, n1=0.07, k0=0.02, k1=0.06, y0=0.75, y1=0.85):
    """rx: the received picture (float HxWx3 0..1)"""
    def ycc(a):
        Y = a @ np.array([.299, .587, .114], np.float32)
        return (a[..., 2] - Y) * np.float32(0.564), (a[..., 0] - Y) * np.float32(0.713)
    cbo, cro = ycc(out.astype(np.float32)); cbx, crx = ycc(rx.astype(np.float32))
    lp = lambda p: cv2.blur(p, (size, size))
    Lbo, Lro, Lbx, Lrx = lp(cbo), lp(cro), lp(cbx), lp(crx)
    no = np.sqrt(Lbo ** 2 + Lro ** 2); nx = np.sqrt(Lbx ** 2 + Lrx ** 2)
    w = np.clip((n1 - no) / (n1 - n0), 0, 1) * np.clip((n1 - nx) / (n1 - n0), 0, 1)
    Yo = cv2.blur((out.astype(np.float32) @ np.array([.299, .587, .114], np.float32)), (9, 9))
    w = w * np.clip((Yo - y0) / (y1 - y0), 0, 1)
    cb = cbo + w * (Lbx - Lbo); cr = cro + w * (Lrx - Lro)
    c = np.sqrt(cb ** 2 + cr ** 2)
    keep = 1 - w * (1 - np.clip((c - k0) / (k1 - k0), 0, 1))
    cb = cb * keep; cr = cr * keep
    dB = (cb - cbo) / np.float32(0.564); dR = (cr - cro) / np.float32(0.713); dG = -(np.float32(0.299) * dR + np.float32(0.114) * dB) / np.float32(0.587)
    return np.clip(out + np.stack([dR, dG, dB], -1), 0, 1).astype(np.float32), float((w > 0.5).mean())

def postfill(den, conf, rx):
    """the three after the chain, as the program runs them; conf None = no map (only the neutral fix)"""
    out = den
    if conf is not None: out = flat_clean(fill(out, conf)[0], conf)[0]
    return neutral(out, rx)[0]
