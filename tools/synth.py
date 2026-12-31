"""Échantillons de la SNES (BRR) et rendu d'une voix : hauteur, enveloppe, bruit. Sert aux percussions et aux bruitages."""
import numpy as np

RATE, FR = 32000, 144               # 144 échantillons = 4,5 ms, une image du pilote
PERIOD = (0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80, 64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1)


def brr(data, loop=0):
    """Décode un son ; rend (échantillons, début de boucle ou None)."""
    out = []; p1 = p2 = 0; end = len(data) // 9 * 9; b = 0; start = None
    while b < end:
        if b == loop: start = len(out)
        h = data[b]; shift, f = h >> 4, h >> 2 & 3
        for k in range(16):
            n = data[b + 1 + k // 2] >> (0 if k & 1 else 4) & 15
            if n > 7: n -= 16
            s = (n << shift) >> 1 if shift < 13 else (-2048 if n < 0 else 0)
            if f == 1: s += p1 + (-p1 >> 4)
            elif f == 2: s += p1 * 2 + (-p1 * 3 >> 5) - p2 + (p2 >> 4)
            elif f == 3: s += p1 * 2 + (-p1 * 13 >> 6) - p2 + (p2 * 3 >> 4)
            s = max(-32768, min(32767, s)); s = ((s & 0x7FFF) ^ 0x4000) - 0x4000
            out.append(s); p2, p1 = p1, s
        b += 9
        if h & 1: return np.array(out, np.float32), start if h & 2 else None
    return np.array(out, np.float32), None


class Env:
    """Enveloppe ADSR de la puce, par pas d'une milliseconde ; niveau de 0 à 1."""
    def __init__(s, ar, dr, sl, sr):
        s.v, s.st, s.rel = 0.0, 0, False
        s.a = 32 / PERIOD[ar * 2 + 1] * (32 if ar < 15 else 1024) / 2048
        s.d = (1 - 1 / 256) ** (32 / PERIOD[dr * 2 + 16]); s.sl = (sl + 1) / 8
        s.s = (1 - 1 / 256) ** (32 / PERIOD[sr]) if sr else 1.0
    def step(s):
        if s.rel: s.v = max(0.0, s.v - 0.125)
        elif s.st == 0:
            s.v += s.a
            if s.v >= 1: s.v, s.st = 1.0, 1
        elif s.st == 1:
            s.v *= s.d
            if s.v <= s.sl: s.st = 2
        else: s.v *= s.s
        return s.v


_noise = None
def noise(n, clock, at=0):
    """Bruit de la puce, à la cadence donnée (0 à 31), à partir de l'échantillon at : repris au début à chaque image, il bourdonnerait."""
    global _noise
    if _noise is None:
        r, o = 0x4000, []
        for _ in range(32767): o.append(((r * 2) & 0x7FFF ^ 0x4000) - 0x4000); r = (r >> 1) | ((r << 14 ^ r << 13) & 0x4000)
        _noise = np.array(o, np.float32)
    p = PERIOD[clock] or 1 << 30
    return _noise[((at + np.arange(n)) // p) % 32767]


class Channel:
    """Une voix de la puce, image par image."""
    def __init__(s): s.x = None; s.pos = 0.0; s.env = None; s.last = 0.0; s.t = 0
    def key_on(s, sample, adsr): s.x, s.loop = sample; s.pos = 0.0; s.env = Env(*adsr)
    def key_off(s):
        if s.env: s.env.rel = True
    def frame(s, step, nck=None):
        """step : pas de lecture (1 = 32 kHz), 4 au plus comme sur la puce."""
        step = min(step, 4.0); s.t += FR
        if s.env is None: return np.zeros(FR, np.float32)
        e = [s.last] + [s.env.step() for _ in range(5)]; s.last = e[-1]
        env = np.interp(np.arange(FR), np.linspace(0, FR, 6), e)
        idx = s.pos + step * np.arange(FR); n = len(s.x); s.pos += step * FR
        if s.loop is not None:
            l = n - s.loop; w = np.where(idx >= n, s.loop + np.mod(idx - s.loop, l), idx)
            if s.pos >= n + l: s.pos = s.loop + (s.pos - s.loop) % l
            i = w.astype(int); j = np.where(i + 1 >= n, s.loop, i + 1)
        else:
            w = idx; i = np.minimum(w.astype(int), n - 1); j = np.minimum(i + 1, n - 1)
            if s.pos >= n: env = np.where(idx >= n, 0, env); s.env = None if idx[0] >= n else s.env
        f = w - np.floor(w)
        y = noise(FR, nck, s.t) if nck is not None else s.x[i] * (1 - f) + s.x[j] * f
        if s.env and s.env.rel and s.last <= 0: s.env = None
        return (y * env).astype(np.float32)


def to_pcm(y, rate_out, gain):
    """Passe de 32 kHz à la cadence voulue (filtre par FFT) puis en 8 bits signés, longueur multiple de 256."""
    y = np.concatenate([y, np.zeros(-len(y) % 1024 + 1024, np.float32)])
    n = int(round(len(y) * rate_out / RATE)); X = np.fft.rfft(y)[:n // 2 + 1]
    if len(X) < n // 2 + 1: X = np.pad(X, (0, n // 2 + 1 - len(X)))
    z = np.fft.irfft(X, n) * n / len(y) / 32768 * gain
    z = np.where(np.abs(z) > 0.7, np.sign(z) * (0.7 + 0.29 * np.tanh((np.abs(z) - 0.7) / 0.29)), z)
    q = np.round(z * 127).astype(np.int8); k = np.nonzero(q)[0]
    q = q[:k[-1] + 1] if len(k) else q[:1]
    # fondu final, puis remplissage
    m = min(32, len(q)); q[-m:] = (q[-m:] * np.linspace(1, 0, m)).astype(np.int8)
    return q.tobytes() + bytes(-len(q) % 256)
