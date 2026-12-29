"""L'écran titre d'origine : la ROM du joueur l'exécute elle-même (cpu816), et chaque image est relevée ici."""
import numpy as np
from cpu816 import Cpu

SCENE, WAIT = 0x0C8080, 0x0C8000


class Shot:
    """L'état de l'affichage pendant une image."""
    def __init__(s, c):
        s.vram, s.oam, s.cg = c.vram[:], c.oam[:], c.cg[:]
        s.io = {k: c.io[0x2100 + k] for k in (5, 0x2C, 0x2D, 0x30, 0x31)}; s.lat = dict(c.latch); s.m7 = list(c.m7); s.hdma = c.ram[0x111]
        s.table = bytes(c.ram[0x10000:0x10200]) if s.hdma else b''; s.light = c.ram[0x110] & 15; s.sfx = c.ram[0x505]


def run(rom):
    c = Cpu(rom); L = []
    def wait():
        if c.ram[0xE2] & 0x40:                              # ce que l'original fait pendant le retour d'écran
            c.ram[0xE2] &= 0xBF; keep = c.a, c.x, c.y, c.d, c.db, c.p, c.pb, c.pc
            c.d, c.db, c.p = 0x4300, 0, 0x24
            c.call(c.ram[0x58] | c.ram[0x59] << 8 | c.ram[0x5A] << 16)
            c.a, c.x, c.y, c.d, c.db, c.p, c.pb, c.pc = keep
        v = (c.ram[0xE97] | c.ram[0xE98] << 8) + 1; c.ram[0xE97], c.ram[0xE98] = v & 255, v >> 8 & 255
        L.append(Shot(c))
    c.hooks[WAIT] = wait
    c.call(SCENE)
    return L


def s13(v): v &= 0x1FFF; return v - 0x2000 if v & 0x1000 else v
def s16(v): return v - 0x10000 if v & 0x8000 else v


def mode7(s):
    v = np.frombuffer(bytes(s.vram), np.uint8); lo = v[0::2]; hi = v[1::2]
    a, b, c, d = (s16(x) for x in s.m7[:4]); cx, cy = s13(s.m7[4]), s13(s.m7[5]); h, o = s13(s.lat.get(0x210D, 0)), s13(s.lat.get(0x210E, 0))
    out = np.zeros((224, 256), np.uint8); x = np.arange(256)
    A, D = [a] * 224, [d] * 224
    if s.hdma & 6:                                          # l'effet de loupe : une échelle par ligne
        T = s.table; W = lambda k: T[k] | T[k + 1] << 8; p = y = 0
        while T[p] and y < 224:
            n, q = T[p], W(p + 1); p += 3
            for i in range(n & 127):
                if y + i < 224: A[y + i] = D[y + i] = s16(W(q + 2 * i if n & 128 else q))
            y += n & 127
    clip = lambda t: (t | ~0x3FF) if t & 0x2000 else t & 0x3FF
    for i in range(224):
        y = i + 1; aa, dd = A[i], D[i]
        X = (aa * clip(h - cx) & ~63) + (b * y & ~63) + (b * clip(o - cy) & ~63) + (cx << 8) + aa * x
        Y = (c * clip(h - cx) & ~63) + (dd * y & ~63) + (dd * clip(o - cy) & ~63) + (cy << 8) + c * x
        X >>= 8; Y >>= 8; ok = (X >= 0) & (X < 1024) & (Y >= 0) & (Y < 1024)
        X = X & 1023; Y = Y & 1023
        out[i] = np.where(ok, hi[lo[(Y >> 3) * 128 + (X >> 3)].astype(int) * 64 + (Y & 7) * 8 + (X & 7)], 0)
    return out


def tile4(v, a):
    r = np.zeros((8, 8), np.uint8)
    for y in range(8):
        p = v[a + 2 * y & 0xFFFF], v[a + 2 * y + 1 & 0xFFFF], v[a + 16 + 2 * y & 0xFFFF], v[a + 17 + 2 * y & 0xFFFF]
        for x in range(8): r[y, x] = sum((p[k] >> (7 - x) & 1) << k for k in range(4))
    return r


def sprites(s):
    """[(x, y, taille, tuile, retournement, palette, priorité)], du premier plan au dernier."""
    L = []
    for i in range(128):
        x, y, t, a = s.oam[4 * i:4 * i + 4]; h = s.oam[512 + i // 4] >> 2 * (i & 3) & 3
        x -= (h & 1) << 8; z = 32 if h & 2 else 16
        if x > -z and x < 256 and (y < 224 or y + z > 256): L.append((x, y - 256 if y >= 240 else y, z, t | (a & 1) << 8, a >> 6, a >> 1 & 7, a >> 4 & 3))
    return L


def spr_image(s, z, t, flip):
    im = np.zeros((z, z), np.uint8)
    for j in range(z // 8):
        for i in range(z // 8):
            n = (t & 0x100) | (t + 16 * j & 0xF0) | (t + i & 15)
            im[8 * j:8 * j + 8, 8 * i:8 * i + 8] = tile4(s.vram, 0x8000 + 32 * n)
    if flip & 1: im = im[:, ::-1]
    return im[::-1] if flip & 2 else im


def plane(s, base, tiles, h, o):
    V = s.vram; im = np.zeros((256, 256), np.uint8); pr = np.zeros((256, 256), bool); known = {}
    for r in range(32):
        for c in range(32):
            e = V[base + 64 * r + 2 * c] | V[base + 64 * r + 2 * c + 1] << 8
            if e & 1023 not in known: known[e & 1023] = tile4(V, tiles + 32 * (e & 1023))
            q = known[e & 1023]
            if e & 0x4000: q = q[:, ::-1]
            if e & 0x8000: q = q[::-1]
            im[8 * r:8 * r + 8, 8 * c:8 * c + 8] = np.where(q, q + (e >> 10 & 7) * 16, 0); pr[8 * r:8 * r + 8, 8 * c:8 * c + 8] = e >> 13 & 1
    h, o = -(s.lat.get(h, 0) & 255), -1 - (s.lat.get(o, 0) & 255)              # la première ligne n'est pas affichée
    return np.roll(im, (o, h), (0, 1))[:224], np.roll(pr, (o, h), (0, 1))[:224]


def draw(s):
    """L'image telle que l'écran la montre, en rouge, vert, bleu sur 5 bits ; pour vérifier et pour les effets."""
    pal = np.frombuffer(bytes(s.cg), '<u2'); P = np.stack([pal & 31, pal >> 5 & 31, pal >> 10 & 31], -1).astype(int)
    ob = np.zeros((224, 256), int); op = np.full((224, 256), -1)
    for x, y, z, t, f, p, pr in reversed(sprites(s)):
        im = spr_image(s, z, t, f); y += 0
        for j in range(z):
            if 0 <= y + j < 224:
                for i in range(z):
                    if im[j, i] and 0 <= x + i < 256: ob[y + j, x + i] = 128 + 16 * p + im[j, i]; op[y + j, x + i] = pr
    if s.io[5] & 7 == 7:
        b1 = mode7(s).astype(int); L = lambda m: [(ob * (op >= 1), 4, m & 16), (b1, 0, m & 1), (ob * (op == 0), 4, m & 16)]
    else:
        b1, p1 = plane(s, 0xC000, 0x8000, 0x210D, 0x210E); b2, p2 = plane(s, 0xD000, 0x8000, 0x210F, 0x2110)
        L = lambda m: [(ob * (op == 3), 4, m & 16), (b1 * p1, 0, m & 1), (b2 * p2, 1, m & 2), (ob * (op == 2), 4, m & 16), (b1 * ~p1, 0, m & 1), (b2 * ~p2, 1, m & 2), (ob * (op < 2), 4, m & 16)]
    def screen(m):
        im = np.zeros((224, 256), int); who = np.full((224, 256), 5)
        for q, w, on in reversed(L(m)):
            if on: im = np.where(q, q, im); who = np.where(q, w, who)
        return im, who
    main, who = screen(s.io[0x2C]); out = P[main]; math = s.io[0x31]
    if math & 63:
        fixed = np.array([s.lat.get('c%d' % k, 0) for k in range(3)])
        if s.io[0x30] & 2: sub, w2 = screen(s.io[0x2D]); add = np.where((w2 == 5)[..., None], fixed, P[sub]); half = (w2 != 5) if math & 64 else False
        else: add = np.broadcast_to(fixed, out.shape); half = bool(math & 64)
        on = (math >> who & 1 != 0) & ((who != 4) | (main >= 192))
        t = out + add; t = np.where(np.asarray(half)[..., None], t >> 1, t)
        out = np.where(on[..., None], np.minimum(t, 31), out)
    return out * s.light // 15


# ---------------------------------------------------------------- vers la Mega Drive
HUES = {3: (1, 0), 4: (1, 1), 5: (2, 0), 7: (2, 1), 6: (3, 0)}      # cristaux, palettes 3 à 7 de l'original : (ligne, moitié de la ligne)
LICENCE = 195                                               # « LICENSED BY NINTENDO » : ce serait faux ici


def pack(px): return ((px[..., 0::2] << 4) | px[..., 1::2]).astype(np.uint8).tobytes()
def tiles(im): h, w = im.shape; return im.reshape(h // 8, 8, w // 8, 8).swapaxes(1, 2)
def logo(q): return q[5] == 0 and q[1] != LICENCE
def column(im): z = im.shape[0] // 8; return tiles(im).swapaxes(0, 1).reshape(z * z, 8, 8)       # l'ordre des tuiles d'un sprite


def convert(rom, words):
    """words : [couleurs SNES sur 15 bits], poids -> [couleurs Mega Drive], choisies ensemble. Rend (texte C, données)."""
    L = run(rom); data = bytearray(); known = {}
    def put(b):
        if b not in known: known[b] = len(data); data.extend(b)
        return known[b]
    end = next(i for i in range(len(L) - 1, 0, -1) if L[i].light == 15) + 1
    # 1. les images entières : le logo qui tourne, puis le cristal qui grandit
    flash = next(i for i, s in enumerate(L) if s.io[0x31] == 0x21); movie, blank = [], np.zeros((224, 256), np.uint8); last = None
    for i in range(end):
        s = L[i]; m7 = s.io[5] & 7 == 7
        if i >= flash and not s.hdma: im = blank
        else: im = mode7(s) if m7 else blank
        im = np.where(im & 15, im, 0).astype(np.uint8)
        if s.hdma: im = im * (im > 16); im = im & 15
        if last is not None and (im == last).all(): continue
        if i > flash + 200: break
        last = im
        ys, xs = np.nonzero(im)
        if not len(ys): movie.append((i, 0, 0, 0, 0, 0, 0, 0)); continue
        x, y = xs.min() // 8, ys.min() // 8; w, h = xs.max() // 8 + 1 - x, ys.max() // 8 + 1 - y
        T = tiles(im)[y:y + h, x:x + w].reshape(-1, 8, 8); at, L2 = {bytes(64): 0}, []; order = []
        for t in T:
            b = t.tobytes()
            if b not in at: at[b] = len(at); order.append(t)
            L2.append(at[b])
        movie.append((i, len(order), put(pack(np.array(order))), put(np.array(L2, '>u2').tobytes()), x, y, w, h))
    # 2. le logo fixe et « Press any button »
    def still(s, keep):
        im = np.zeros((240, 272), np.uint8)
        for x, y, z, t, f, p, pr in reversed([q for q in sprites(s) if keep(q)]):
            q = spr_image(s, z, t, f); a = im[y:y + z, x:x + z]; a[:] = np.where(q, q, a)
        im = im[:224, :256]; u, inv = np.unique(tiles(im).reshape(-1, 64), axis=0, return_inverse=True)
        return u, inv.reshape(28, 32)
    count = lambda s: sum(map(logo, sprites(s)))
    press = next(i for i in range(flash + 200, end) if count(L[i]) > count(L[flash + 200]))
    u0, m0 = still(L[flash + 200], logo); old = {q[:4] for q in sprites(L[flash + 200])}
    u1, m1 = still(L[press], lambda q: logo(q) and q[:4] not in old)
    stills = [(len(u), put(pack(u.reshape(-1, 8, 8))), put(m.astype('>u2').tobytes())) for u, m in ((u0, m0), (u1, m1))]
    # 3. les cristaux et leurs lueurs, image par image
    start = next(i for i in range(flash + 60, end) if L[i].io[5] & 7 == 1 and any(q[5] > 2 for q in sprites(L[i])))
    pics, steps, sheet = {}, [], []
    def pic(s, z, t, half):
        k = z, t, half
        if k not in pics:
            im = spr_image(s, z, t, 0)
            if not im.any(): pics[k] = None
            else: pics[k] = sum(len(a) for a in sheet); sheet.append(column(np.where(im > 1, im + 6 * half, im)))
        return pics[k]
    for i in range(start, end):
        s = L[i]; dim = s.io[0x31] & 0x10 != 0; R = []
        for x, y, z, t, f, p, pr in sprites(s):
            if p < 3 or y < 0: continue
            line, half = HUES[p]; n = pic(s, z, t, half)
            if n is None: continue
            glow = pr == 0 and p > 3                        # une lueur : assombrie tant qu'elle est dans son cristal
            R += [x + 32, y, n | line << 13 | (0 if glow and y > 124 else 0x8000) | (z == 32) << 12]
        b = np.array([len(R) // 3] + R, '>u2').tobytes()
        if steps and steps[-1][1:] == [b, dim]: steps[-1][0] += 1
        else: steps.append([1, b, dim])
    # les quatre cristaux éteints sont sur un plan de décor
    shade = next(i for i in range(start, end) if L[i].io[0x31] & 0x10); s = L[shade + 100]; V = s.vram; cells, at, dark = [], {}, []
    for r in range(32):
        for c in range(32):
            e = V[0xC000 + 64 * r + 2 * c] | V[0xC001 + 64 * r + 2 * c] << 8; im = tile4(V, 0x8000 + 32 * (e & 1023)); p = (e >> 10 & 7) + 2         # mêmes couleurs que les sprites
            if not im.any() or p not in HUES: continue
            line, half = HUES[p]; im = np.where(im > 1, im + 6 * half, im); b = im.tobytes()
            if b not in at: at[b] = len(at); dark.append(im)
            cells += [r << 8 | c, at[b] | line << 13]
    cg = lambda n: s.cg[2 * n] | s.cg[2 * n + 1] << 8
    pal = [0] * 64
    pal[1:11] = words([cg(k) for k in range(1, 11)], [1] * 10)
    for p, (line, half) in HUES.items():
        for k, v in enumerate(words([cg(16 * (8 + p) + k) for k in range(1, 8)], [0, 4, 4, 4, 4, 3, 2]), 1): pal[16 * line + (1 if k == 1 else k + 6 * half)] = v
    white = [min(7, (L[i].lat.get('c0', 0) * 7 + 15) // 31) for i in range(flash, flash + 40) if L[i].io[0x31] == 0x21]
    hit = next((i for i in range(end) if L[i].sfx not in (0, 0xFF)), flash)
    pc = put(pack(np.concatenate(sheet))); npc = sum(len(a) for a in sheet); pd = put(pack(np.array(dark)))
    c = ['const TitleMovie title_movie[] = {']
    c += ['    { %d, %d, %d, %d, %d, %d, (const u32 *)(title_bin + %d), (const u16 *)(title_bin + %d) },' % (i, n, x, y, w, h, a, b) for i, n, a, b, x, y, w, h in movie]
    c += ['};', 'const TitleStep title_step[] = {']
    c += ['    { %d, %d, (const u16 *)(title_bin + %d) },' % (n, d, put(b)) for n, b, d in steps]
    c += ['};', 'const u16 title_cells[] = { %s, 0xFFFF };' % ', '.join(map(str, cells)), 'const u8 title_white[] = { %s, 255 };' % ', '.join(map(str, white)),
          'const TitleData title_data = { %d, %d, %d, %d, %d, %d,\n    { %s },\n    { %s }, (const u32 *)(title_bin + %d), %d, (const u32 *)(title_bin + %d), %d };' % (
              len(movie), len(steps), flash, hit, start, press, ', '.join('0x%03X' % v for v in pal),
              ', '.join('{ (const u32 *)(title_bin + %d), (const u16 *)(title_bin + %d), %d }' % (a, b, n) for n, a, b in stills), pc, npc, pd, len(dark))]
    print('écran titre : %d images animées, %d étapes, %d Ko' % (len(movie), len(steps), len(data) // 1024))
    return '\n'.join(c) + '\n', data
