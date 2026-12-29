import numpy as np

DAC = [0, 49, 87, 119, 146, 174, 206, 255]       # niveaux d'une vraie console, inégaux
GEN = [(r, g, b) for r in range(8) for g in range(8) for b in range(8)]
def _lin(c):
    c = np.asarray(c, float) / 255
    return np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)
def cielab(rgb):
    l = _lin(rgb)
    xyz = l @ np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]]).T
    xyz = xyz / [0.9505, 1.0, 1.089]
    f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1) / 100
GEN_LAB = cielab([[DAC[v] for v in g] for g in GEN])
def chroma_ref(c1, c2):

    return np.sqrt(c1 * c2)
def cie94_sq(a, b):

    a, b = cielab(a) * 100, cielab(b) * 100
    c1, c2 = np.hypot(a[..., 1], a[..., 2]), np.hypot(b[..., 1], b[..., 2])
    dh2 = np.maximum(((a[..., 1:] - b[..., 1:]) ** 2).sum(-1) - (c1 - c2) ** 2, 0)
    c = chroma_ref(c1, c2)
    return (a[..., 0] - b[..., 0]) ** 2 + ((c1 - c2) / (1 + 0.045 * c)) ** 2 + dh2 / (1 + 0.015 * c) ** 2
def md_word(g):
    return g[2] << 9 | g[1] << 5 | g[0] << 1

def snes_rgb(c15):

    return ((c15 & 31) * 255 // 31, (c15 >> 5 & 31) * 255 // 31, (c15 >> 10 & 31) * 255 // 31)
AB_K = 1.0
HUE_K = 0.0
CONTRAST_K = 1.5
FLIP = 0.02
MERGE_DE = 0.035
CANDS = 14
AB_SLACK = 0.02
FLIP_COST = 0.004
MERGE_COST = 0.003
DRIFT = 6.0       # une matière (palette SNES) doit garder sa teinte moyenne, même si chaque couleur s'arrondit
def convert(rgbs, weights=None, adj=None, group=None):
    n = len(rgbs)
    if not n: return []
    src = cielab(rgbs)
    w = np.ones(n) if weights is None else np.asarray(weights, float) + 1e-3
    share = w / w.sum()
    a = np.ones((n, n)) if adj is None else np.asarray(adj, float)
    if group is not None and np.ndim(group) == 2 and len(group):             # couleurs voisines : celles des mêmes tuiles
        g = np.asarray(group, float); g = g / np.maximum(g.sum(1), 1e-9)[:, None] * np.sqrt(g.sum(1))[:, None]
        a = g.T @ g
    a = a + a.T
    np.fill_diagonal(a, 0)
    if a.sum(): a = a / a.sum() * w.sum()
    d = GEN_LAB[None, :, :] - src[:, None, :]
    c_src = np.hypot(src[:, 1], src[:, 2])[:, None] * 100
    c_gen = np.hypot(GEN_LAB[:, 1], GEN_LAB[:, 2])[None, :] * 100
    dc = (c_gen - c_src) / 100
    dh2 = np.maximum(d[:, :, 1] ** 2 + d[:, :, 2] ** 2 - dc ** 2, 0)
    c_ref = chroma_ref(c_src, c_gen)
    err = d[:, :, 0] ** 2 + (dc / (1 + 0.045 * c_ref)) ** 2 + AB_K * dh2 / (1 + 0.015 * c_ref) ** 2
    cands = np.argsort(err, 1)[:, :CANDS]
    ab = np.sqrt(d[:, :, 1] ** 2 + d[:, :, 2] ** 2)
    ab_max = ab[np.arange(n), cands[:, 0]] + AB_SLACK
    cands = [[g for g in c if ab[i, g] <= ab_max[i]] for i, c in enumerate(cands)]
    pick = np.array([c[0] for c in cands])
    dl_src = src[:, 0][:, None] - src[:, 0][None, :]
    de_src = np.sqrt(((src[:, None, :] - src[None, :, :]) ** 2).sum(2))
    def pair_cost(i, gi, sel):
        lg = GEN_LAB[gi, 0] - GEN_LAB[sel, 0]
        c = CONTRAST_K * a[i] * (lg - dl_src[i]) ** 2
        flip = (np.abs(dl_src[i]) > FLIP) & (lg * dl_src[i] < 0)
        c = c + a[i] * flip * FLIP_COST
        merge = (sel == gi) & (de_src[i] > MERGE_DE)
        c = c + a[i] * merge * MERGE_COST
        c[i] = 0
        return c.sum()
    # group : numéro de matière de chaque couleur, ou une ligne de poids par matière (tuile)
    mats = np.zeros((0, n)) if group is None else np.asarray(group, float)
    if mats.ndim == 1: mats = np.stack([w * (mats == k) for k in np.unique(mats)])
    lin = _lin(rgbs); glin = _lin([[DAC[v] for v in g] for g in GEN]); gw = np.maximum(mats.sum(1), 1e-9)
    def seen(q): return cielab(np.clip(np.where(q > 0.0031308, 1.055 * np.maximum(q, 1e-9) ** (1 / 2.4) - 0.055, q * 12.92), 0, 1) * 255)
    want = seen(mats @ lin / gw[:, None])
    def drift(i, sel):
        on = mats[:, i] > 0
        return DRIFT * float((gw[on] * ((seen(mats[on] @ glin[sel] / gw[on][:, None]) - want[on]) ** 2).sum(1)).sum())
    for _ in range(12):
        changed = False
        for i in np.argsort(-w):
            best, bc = pick[i], None
            for g in cands[i]:
                old = pick[i]; pick[i] = g; far = drift(i, pick) if group is not None else 0; pick[i] = old
                cost = w[i] * err[i, g] + pair_cost(i, g, pick) + far
                if bc is None or cost < bc - 1e-12: best, bc = g, cost
            if best != pick[i]: pick[i] = best; changed = True
        if not changed: break
    return [GEN[k] for k in pick]

def nearest(rgb):
    return convert([rgb])[0]
def nearest_tinted(rgb, tol=45, cmin=3):
    g0 = nearest(rgb)
    if not g0[0] == g0[1] == g0[2]:
        return g0
    s = cielab([rgb])[0] * 100
    if np.hypot(s[1], s[2]) < cmin:
        return g0
    h = np.degrees(np.arctan2(s[2], s[1]))
    g = GEN_LAB * 100
    gh = np.degrees(np.arctan2(g[:, 2], g[:, 1]))
    ok = np.array([min(c) == g0[0] and max(c) > g0[0] for c in GEN]) & (np.abs((gh - h + 180) % 360 - 180) <= tol)
    if not ok.any():
        return g0
    d = ((g - s) ** 2).sum(1)
    d[~ok] = 1e9
    return GEN[int(d.argmin())]

def show(g):
    return tuple(DAC[v] for v in g)
