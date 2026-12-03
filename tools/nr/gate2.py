"""Strict edge gate for the correction stage (numpy/OpenCV; depends only on the bilateral output b, so it needs no gradients).
An edge must be (1) well above the picture's own noise floor, (2) coherent (one orientation over a few px, unlike noise blobs),
(3) connected to a strong edge (hysteresis), (4) part of a component of at least MINPIX pixels. Then widened by 2 px and softened."""
import numpy as np, cv2
MINPIX = 20
def gate(b, k_lo=3.0, k_hi=6.0, c_lo=0.35, c_hi=0.55, floor=0.015):
    y = (0.299 * b[..., 0] + 0.587 * b[..., 1] + 0.114 * b[..., 2]).astype(np.float32)
    ys = cv2.GaussianBlur(y, (0, 0), 0.8)
    gx = cv2.Sobel(ys, cv2.CV_32F, 1, 0, ksize=3) / 8; gy = cv2.Sobel(ys, cv2.CV_32F, 0, 1, ksize=3) / 8
    mag = np.sqrt(gx * gx + gy * gy)
    jxx = cv2.GaussianBlur(gx * gx, (0, 0), 1.5); jyy = cv2.GaussianBlur(gy * gy, (0, 0), 1.5); jxy = cv2.GaussianBlur(gx * gy, (0, 0), 1.5)
    tr = jxx + jyy; det = np.sqrt((jxx - jyy) ** 2 + 4 * jxy * jxy)
    coh = (det / (tr + 1e-9)) ** 2                                   # 1 = one orientation (edge), ~0 = isotropic (noise)
    nf = max(float(np.median(mag)), floor / k_lo)                   # noise floor of this picture
    weak = (mag > k_lo * nf) & (coh > c_lo)
    strong = (mag > k_hi * nf) & (coh > c_hi)
    n, lab, st, _ = cv2.connectedComponentsWithStats(weak.astype(np.uint8), connectivity=8)
    keep = np.zeros(n, bool); keep[np.unique(lab[strong])] = True; keep[0] = False
    keep &= st[:, cv2.CC_STAT_AREA] >= MINPIX
    g = keep[lab].astype(np.float32)
    g = cv2.dilate(g, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5)))
    return cv2.GaussianBlur(g, (0, 0), 0.8)
def gate_old(b):
    import torch, corr
    t = torch.from_numpy(np.ascontiguousarray(b)).permute(2, 0, 1)[None].float()
    return corr.gate_t(t)[0, 0].numpy()
