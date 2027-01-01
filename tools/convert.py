"""usage : python3 tools/convert.py ROM.sfc [--png]
Convertit la ROM SNES de Final Fantasy Mystic Quest (US) en données Mega Drive dans src/ (data.s, data.c, data.h, bin/).
--png : dessine aussi chaque zone, avec les couleurs Mega Drive, dans out/zones/."""
import itertools, collections, os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import colorconv, ffmq, motion, music, revision, screens, scripts, title
from cpu816 import Cpu
from lang import tr

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TILE_BG = 16                        # 1re tuile de décor (SGDK garde les 16 premières)
MAX_OBJ = 24
INK = [0x000, 0xA40, 0xEEE]         # couleurs 13 à 15 de la palette des sprites : ombre, fond et texte des fenêtres


def md(c): return c[2] << 9 | c[1] << 5 | c[0] << 1


def to_md(rgb, weight, group=None):
    """couleurs SNES (0-31) -> couleurs Mega Drive (0-7), choisies ensemble (colorconv.py de ff6gen)"""
    return colorconv.convert([tuple(int(v) * 255 // 31 for v in c) for c in rgb], weight, group=group)


def reduce(cols, limit):
    """{couleur: poids} -> {couleur: couleur gardée}, en fusionnant les plus proches jusqu'à limit"""
    lab = {c: colorconv.cielab([colorconv.DAC[v] for v in c]) for c in cols}
    groups = {c: [c] for c in cols}
    w = dict(cols)
    while len(groups) > limit:
        ks = list(groups)
        best = min(((min(w[a], w[b]) * float(((lab[a] - lab[b]) ** 2).sum()) + 1e-9 * float(((lab[a] - lab[b]) ** 2).sum()), a, b)
                   for i, a in enumerate(ks) for b in ks[i + 1:]), key=lambda t: t[0])
        a, b = best[1:]
        if w[a] < w[b]: a, b = b, a
        groups[a] += groups.pop(b); w[a] += w[b]
    return {c: k for k, g in groups.items() for c in g}


class Layers:
    """Une carte vue par une zone : premier plan (palettes 0-7) et second plan (8-15), avec les mélanges de couleurs de la SNES calculés d'avance.
    dim : 0 aucun, 1 second plan à demi éclairé, 2 premier plan à demi éclairé, 3 voile (moyenne avec le bloc fog)"""
    def __init__(self, m, dim=0, fog=None):
        self.id, self.w, self.h, self.cells, self.px, self.prop, self.m, self.dim = m.id, m.w, m.h, m.cells, m.px, m.prop, m, dim
        a = m.pal.astype(float); b = a.copy()
        if dim == 1: b = b / 2
        if dim == 2: a = a / 2
        if dim == 3: a = (a + mist(m, fog)) / 2
        self.pal = np.concatenate([a, b])

    def quad(self, cell): return self.m.quad(cell)
    def quad_b(self, cell): return [(t, p + (8 if self.dim else 0), h) for t, p, h in self.m.quad(cell)]


def mist(m, block): return np.concatenate([m.pal[p][m.px[t]].reshape(-1, 3) for t, p, _ in m.quad(block)]).mean(0)


class BgPalette:
    """8 palettes SNES de 7 couleurs -> 3 palettes Mega Drive de 15 (2 pour la carte du monde, dont les lieux prennent la troisième)"""
    def __init__(self, m, extra=(), bins=3, glow=(), behind=()):
        use = collections.Counter()
        for cell, n in zip(*np.unique(m.cells & 127, return_counts=True)):
            for t, p, _ in m.quad(cell) + (m.quad_b(cell) if cell in behind else []):
                for c, k in zip(*np.unique(m.px[t], return_counts=True)):
                    if c: use[p, int(c)] += int(n * k)
        for cell in extra:
            for t, p, _ in m.quad_b(cell):
                for c, k in zip(*np.unique(m.px[t], return_counts=True)):
                    if c: use[p, int(c)] += int(k) * 60
        for cell in range(128):                         # blocs posés par les scripts : poids minime
            for t, p, _ in m.quad(cell) + (m.quad_b(cell) if cell in behind else []):
                for c in np.unique(m.px[t]):
                    if c: use[p, int(c)] += 0
        keys = sorted(use)
        # chaque tuile fréquente garde sa teinte moyenne : une matière est un mélange de deux ou trois couleurs
        seen = collections.Counter()
        for cell, n in zip(*np.unique(m.cells & 127, return_counts=True)):
            for t, p, _ in m.quad(cell): seen[m.px[t].tobytes(), p] += int(n)
        at, mats = {k: i for i, k in enumerate(keys)}, []
        for (px, p), n in seen.most_common(60):
            row = np.zeros(len(keys))
            for c, k in zip(*np.unique(np.frombuffer(px, np.uint8), return_counts=True)):
                if c: row[at[p, int(c)]] += int(k) * n
            if row.any(): mats.append(row)
        got = to_md([m.pal[p][c] for p, c in keys], [use[k] for k in keys], mats) if keys else []
        col = dict(zip(keys, map(tuple, got)))
        self.textured(m, col, seen, extra)
        pals = sorted({p for p, _ in keys}, key=lambda p: -sum(use[p, c] for c in range(1, 8)))
        pals, tail = pals[:9], pals[9:]                 # au-delà, les palettes rares vont là où elles gênent le moins
        best = None

        def cost(sets):
            t = 0
            for s in sets:
                w = collections.Counter()
                for p in s:
                    for c in range(1, 8):
                        if (p, c) in col: w[col[p, c]] += use[p, c]
                t += sum(sorted(w.values())[:max(0, len(w) - 15)]) * 100 + max(0, len(w) - 15)
            return t

        def rec(i, sets):
            nonlocal best
            if best and best[0] == 0: return
            if i == len(pals):
                c = cost(sets)
                if best is None or c < best[0]: best = (c, [list(s) for s in sets])
                return
            seen_empty = False
            for s in sets:
                if not s:
                    if seen_empty: continue
                    seen_empty = True
                s.append(pals[i]); rec(i + 1, sets); s.pop()
        rec(0, [[] for _ in range(bins)])
        for p in tail:
            k = min(range(bins), key=lambda k: cost(best[1][:k] + [best[1][k] + [p]] + best[1][k + 1:]))
            best[1][k].append(p)
        self.line, self.lut, self.words, self.glow = {}, {}, [], {}
        for k, s in enumerate(best[1]):
            w = collections.Counter()
            for p in s:
                for c in range(1, 8):
                    if (p, c) in col: w[col[p, c]] += use[p, c] + 1
            own = [c for c in glow if 7 in s and use[7, c]]                # couleurs qui changent toutes seules : une place chacune
            for c in own: w[col[7, c]] -= use[7, c] + 1
            keep = reduce({c: n for c, n in w.items()}, 15 - len(own)) if w else {}
            slots = sorted(set(keep.values()))
            self.words.append([0] + [md(c) for c in slots] + [md(col[7, c]) for c in own] + [0] * (15 - len(slots) - len(own)))
            for p in s:
                self.line[p] = k
                self.lut[p] = np.array([0] + [slots.index(keep[col[p, c]]) + 1 if (p, c) in col else 0 for c in range(1, 8)], np.uint8)
                if p == 7:
                    for i, c in enumerate(own): self.lut[7][c] = len(slots) + 1 + i; self.glow[c] = k * 16 + len(slots) + 1 + i
        back = tuple(to_md([m.pal[0][0]], [1])[0])
        self.words[0][0] = md(back)

    @staticmethod
    def textured(m, col, seen, extra):
        """Dans la pénombre, deux teintes proches tombent souvent sur la même couleur Mega Drive et un sol pavé devient uni :
        on leur en donne deux voisines, qui gardent ensemble la teinte moyenne"""
        tiles = [(px, p) for (px, p), _ in seen.most_common()] + [(m.px[t].tobytes(), p) for cell in extra for t, p, _ in m.quad_b(cell)]
        for px, p in tiles:
            u, n = np.unique(np.frombuffer(px, np.uint8), return_counts=True)
            u, n = [int(c) for c, k in zip(u, n) if c and k >= 8], np.array([k for c, k in zip(u, n) if c and k >= 8], float)
            if len(u) < 2 or len({col[p, c] for c in u}) > 1: continue
            lab = colorconv.cielab([[float(v) * 255 / 31 for v in m.pal[p][c]] for c in u]); n /= n.sum()
            if max(float(((i - j) ** 2).sum()) for i in lab for j in lab) < 0.06 ** 2: continue
            near = [np.argsort(((colorconv.GEN_LAB - l) ** 2).sum(1))[:10] for l in lab]
            lo, hi = int(lab[:, 0].argmin()), int(lab[:, 0].argmax())
            best = None
            for way in itertools.product(*near):
                g = colorconv.GEN_LAB[list(way)]
                if g[hi, 0] - g[lo, 0] < 0.5 * (lab[hi, 0] - lab[lo, 0]): continue
                if abs(g[hi, 0] - g[lo, 0]) < 0.02: continue
                e = float((((g - lab) ** 2).sum(1) * n).sum() + 2 * (((g - lab) * n[:, None]).sum(0) ** 2).sum())
                if best is None or e < best[0]: best = e, way
            if best:
                for c, i in zip(u, best[1]): col[p, c] = colorconv.GEN[int(i)]

    def index(self, p, px): return self.lut[p][px] if p in self.lut else np.zeros_like(px)


class Pool:
    """blocs d'octets sans doublons, réunis dans un seul fichier"""
    def __init__(self): self.at, self.data = {}, bytearray()

    def add(self, b, align=2):
        b = bytes(b)
        if b not in self.at:
            while len(self.data) % align: self.data.append(0)
            self.at[b] = len(self.data); self.data += b
        return self.at[b]


def pack4(px):
    p = np.asarray(px, np.uint8).reshape(-1, 2)
    return (p[:, 0] << 4 | p[:, 1]).astype(np.uint8).tobytes()


def build_map(m, pool, extra=(), bins=3, glow=(), live={}, behind=()):
    """tuiles, blocs et propriétés d'une carte ; live : {numéro d'animation: pistes de motion.tile_tracks}"""
    pal = BgPalette(m, extra, bins, glow, behind)
    moving, slot = {t[0] for tr in live.values() for t in tr}, {}
    tiles, order = {}, [np.zeros((8, 8), np.uint8)]
    tiles[order[0].tobytes()] = 0
    def blocks(quad, cells):
        out = []
        for cell in range(128):
            for t, p, h in quad(cell):
                if cell not in cells: out.append(0); continue
                q = pal.index(p, m.px[t])
                k = tiles.get(q.tobytes())
                if t in moving:                         # tuile animée : la sienne, jamais partagée
                    if (t, p) not in slot: slot[t, p] = len(order); order.append(q)
                    k = slot[t, p]
                elif k is None:
                    r = tiles.get(q[:, ::-1].tobytes())
                    if r is not None: k, h = r, h ^ 1
                    else: k = tiles[q.tobytes()] = len(order); order.append(q)
                out.append(TILE_BG + k | h << 11 | pal.line.get(p, 0) << 13)
        return out
    meta = blocks(m.quad, range(128))
    meta_b = blocks(m.quad_b, set(behind) | set(extra)) if m.dim else meta
    anim = {}
    for n, tr in live.items():
        for t, period, kind, seq in tr:
            for (u, p), k in slot.items():
                if u == t:
                    f = motion.frames(m.px, t, kind, seq)
                    anim.setdefault(n, []).append((TILE_BG + k, period, len(f), pool.add(pack4(np.stack([pal.index(p, q) for q in f])))))
    return dict(live=anim, pal=pal, n=len(order), tiles=pool.add(pack4(np.stack(order))),
                meta=pool.add(struct.pack('>512H', *meta)), meta_b=pool.add(struct.pack('>512H', *meta_b)), prop=pool.add(m.prop.tobytes()),
                cells=pool.add(m.cells.tobytes()), w=m.w, h=m.h, src=m, loop=loops(m))


def loops(m):
    """bords par où l'on peut sortir et revenir de l'autre côté : 1 gauche-droite, 2 haut-bas"""
    free = (m.prop[m.cells & 127, 0] & 7) != 7
    return int((free[:, 0] & free[:, -1]).any()) | int((free[0] & free[-1]).any()) << 1


def with_black(w, limit):
    """{couleur: poids} -> (couleurs gardées, {couleur: numéro}) ; le noir a sa place, la même que l'ombre des fenêtres"""
    keep = reduce({c: n for c, n in w.items() if c != (0, 0, 0)}, limit)
    slots = sorted(set(keep.values()))
    at = {c: slots.index(k) + 1 for c, k in keep.items()}
    at[0, 0, 0] = screens.BLACK
    return slots, at


def treasure(o):
    """un grand coffre doit rester rouge : sans lui l'histoire ne continue pas, il ne faut pas le prendre pour un coffre vide"""
    return 3 if o.type == 2 and o.sprite == 36 else 1


def sprite_palette(rom, spr, objs, hero, glow=(), mixes=()):
    """couleurs du héros et des objets de la zone -> 12 couleurs + 3 pour le texte"""
    use = collections.Counter()
    kinds = {(o.sprite, o.motion, o.pal): o for o in objs}.values()     # chaque sorte de personnage compte une fois et demie au plus
    for px, p, w in [(hero, 7, 3)] + [(spr.object(o), o.pal, treasure(o)) for o in kinds]:
        for c, n in zip(*np.unique(px, return_counts=True)):
            if c: use[p, int(c)] += int(n) * w
    keys = sorted(use)
    col = dict(zip(keys, map(tuple, to_md([spr.pal[p][c] for p, c in keys], [use[k] for k in keys], [p for p, c in keys]))))
    for p, c in keys:                                   # un contour presque noir reste gris foncé : le bleu marine de la Mega Drive se verrait trop
        if 0 < max(spr.pal[p][c]) <= 8: col[p, c] = colorconv.GEN[int(((colorconv.GEN_LAB - colorconv.cielab([float(v) * 255 / 31 for v in spr.pal[p][c]])) ** 2).sum(1).argmin())]
    w = collections.Counter()
    for k in keys: w[col[k]] += use[k]
    for rgb, some in mixes:                             # les jambes vues à travers l'eau
        for c, n in zip(*np.unique(np.round(rgb[some] / 2).astype(int), axis=0, return_counts=True)):
            w[tuple(colorconv.nearest(tuple(int(min(v * 2, 31)) * 255 // 31 for v in c)))] += int(n) * WET
    own = [c for c in glow if use[5, c]][:4]            # couleurs qui changent toutes seules
    for c in own:
        w[col[5, c]] -= use[5, c]
        if not w[col[5, c]]: del w[col[5, c]]
    slots, at = with_black(w, 11 - len(own))            # la 12e : l'or des jauges de vie
    for c in (4, 3, 5, 6, 7):                           # s'il reste de la place : les couleurs des outils
        g = tuple(colorconv.nearest(tuple(int(v) * 255 // 31 for v in spr.pal[6][c])))
        if len(slots) < 11 - len(own) and g not in slots: slots.append(g)
    keep = [md(c) for c in slots]
    # les outils du héros (palette 6) et ses autres gestes prennent les couleurs les plus proches, blanc et noir compris
    near = {i + 1: c for i, c in enumerate(slots)}
    near[screens.BLACK], near[screens.WHITE], near[12] = (0, 0, 0), (7, 7, 7), (7, 6, 0)
    lut = {}
    for p in range(8):
        lut[p] = np.array([0] + [at.get(col[p, c], 0) if (p, c) in col else 0 for c in range(1, 8)], np.uint8)
        for c in range(1, 8):                           # couleur vue seulement dans une autre image de l'objet
            if (p, c) not in col and (p > 5 or any(k[0] == p for k in keys)):
                g = tuple(colorconv.nearest(tuple(int(v) * 255 // 31 for v in spr.pal[p][c])))
                a = colorconv.cielab([colorconv.DAC[v] for v in g])
                gray = 1
                if p == 6 and c in (2, 4, 5): gray = np.array([1, 3, 3]); a = colorconv.cielab([[int(v) * 255 / 31 for v in spr.pal[p][c]]])       # les gris des outils et des bulles restent gris
                lut[p][c] = min(near, key=lambda i: float((((colorconv.cielab([colorconv.DAC[v] for v in near[i]]) - a) * gray) ** 2).sum()))
    for i, c in enumerate(own): keep.append(md(col[5, c])); lut[5][c] = len(keep); lut['glow', c] = 48 + len(keep)
    return [0] + keep + [0] * (11 - len(keep)) + [0x0CE] + INK, lut


def lend(spr, objs, hero, bgw, spare, moving, apart):
    """Un personnage peut prendre une palette du décor : celle dont les couleurs lui vont, ou qui a des places libres (spare), remplies ici dans bgw.
    Chaque palette SNES va là où l'écart total est le plus petit, la dernière ligne restant au héros ;
    apart : palettes qui ne prennent rien au décor, qui va s'assombrir sans elles. -> {image: (écart, ligne, couleurs)}"""
    kinds = {(o.sprite, o.motion, o.pal): o for o in objs}
    use = collections.defaultdict(lambda: np.full(8, 2.0))
    for o in kinds.values():
        for f in ([(f, 0) for f in range(4)] if o.motion < 5 else [()]): use[o.pal] += np.bincount(spr.object(o, *f).ravel(), minlength=8)[:8] * treasure(o) / (4 if o.motion < 5 else 1)
    use[7] = use[7] + np.bincount(hero.ravel(), minlength=8)[:8]
    for u in use.values(): u[0] = 0
    pals = sorted(p for p in use if p != 7)
    lab = {p: colorconv.cielab([[float(v) * 255 / 31 for v in c] for c in spr.pal[p]]) for p in use}
    md3 = {p: [None] + [tuple(c) for c in to_md([spr.pal[p][c] for c in range(1, 8)], list(use[p][1:]))] for p in use}
    see = lambda c: colorconv.cielab([colorconv.DAC[v] for v in c])
    near = {p: [colorconv.GEN[int(((colorconv.GEN_LAB - l) ** 2).sum(1).argmin())] for l in lab[p]] for p in use}
    memo = {}

    def line(k, group):
        """(écart, couleurs ajoutées) si ces palettes vont dans la ligne k"""
        if (k, group) in memo: return memo[k, group]
        want = np.concatenate([lab[p][1:] for p in group]) if group else np.zeros((0, 3)); w = np.concatenate([use[p][1:] for p in group]) if group else np.zeros(0)
        if k == 3: have, room = [(0, 0, 0), (7, 7, 7)], 11
        else: have, room = [c for i, c in enumerate(bgw[k]) if i and i not in spare[k] and k * 16 + i not in moving], len(spare[k])
        dist = ((want[:, None] - np.stack([see(c) for c in have])[None]) ** 2).sum(-1).min(1) if have else np.full(len(want), 9.0)
        if k < 3:
            for i, p in enumerate(group):
                if p in apart: dist[7 * i:7 * i + 7] = 9
        more = []
        for _ in range(room if group else 0):
            best = min(({q[p][c] for q in (md3, near) for p in group for c in range(1, 8)} - set(more)), key=lambda c: float((np.minimum(dist, ((want - see(c)) ** 2).sum(1)) * w).sum()), default=None)
            if best is None: break
            new = np.minimum(dist, ((want - see(best)) ** 2).sum(1))
            if ((dist - new) * w).sum() < 1e-6: break
            dist = new; more.append(best)
        memo[k, group] = float((dist * w).sum()), more
        return memo[k, group]

    best = None
    for way in itertools.product((3, 0, 1, 2)[:len(bgw) + 1], repeat=len(pals)):
        group = [tuple(p for p, k in zip(pals, way) if k == n) for n in range(3)] + [(7,) + tuple(p for p, k in zip(pals, way) if k == 3)]
        e = sum(line(k, g)[0] for k, g in enumerate(group) if k == 3 or g)
        if best is None or e < best[0] - 1e-6: best = e, way, group
    out = {}
    for k in range(3):
        if not best[2][k]: continue
        for i, c in zip(spare[k], line(k, best[2][k])[1]): bgw[k][i] = c
        mine = spare[k][:len(line(k, best[2][k])[1])]
        for p in best[2][k]:
            full = [i for i in range(1, 16) if i in mine or (i not in spare[k] and p not in apart and k * 16 + i not in moving)]
            dist = ((lab[p][:, None] - np.stack([see(bgw[k][i]) for i in full])[None]) ** 2).sum(-1); at = dist.argmin(1)
            lut = np.array([0] + [full[at[c]] for c in range(1, 8)], np.uint8)
            for q in kinds:
                if q[2] == p: out[q] = float((use[p] * dist.min(1)).sum() / use[p].sum()), k, lut
    return out


def blend(spr, m, block, dark):
    """Jambes du héros dans l'eau ou le sable : la moyenne de leurs couleurs et du décor qu'elles cachent, comme le mélange de la SNES
    (dark : seulement assombries de moitié, dans les grottes ; relevé sur la SNES). -> couleurs 0-31 des huit images 16x8, pixels opaques"""
    q = [m.pal[p][m.px[t][:, ::-1] if h & 1 else m.px[t]] for t, p, h in m.quad(block)]
    water = np.concatenate([q[2], q[3]], 1).astype(float)           # le motif de l'eau tombe toujours pareil sous le héros
    ims = np.stack([spr.hero(f, s)[8:] for f in range(4) for s in range(2)])
    leg = spr.pal[7][ims].astype(float)
    return leg / 2 if dark else (leg + water) / 2, ims != 0


def wet_legs(mix, words, moving):
    """-> palette qui leur va le mieux, leurs tuiles, écart moyen"""
    want, some = colorconv.cielab(mix[0] * 255 / 31), mix[1]; best = None
    for k in range(4):
        ok = [i for i in range(1, 16) if k * 16 + i not in moving and (k < 3 or i < 12)]
        have = colorconv.cielab([[colorconv.DAC[words[k * 16 + i] >> n & 7] for n in (1, 5, 9)] for i in ok])
        dist = ((want[..., None, :] - have) ** 2).sum(-1); e = float(dist.min(-1)[some].mean())
        if best is None or e < best[0]: best = e, k, np.where(some, np.array(ok)[dist.argmin(-1)], 0).astype(np.uint8)
    return best[1], b''.join(pack4(np.stack([im[:, :8], im[:, 8:]])) for im in best[2]), best[0]


WET = 2
def sprite_block(im):
    """16x16 -> 4 tuiles, colonne par colonne comme un sprite Mega Drive"""
    return pack4(np.stack([im[:8, :8], im[8:, :8], im[:8, 8:], im[8:, 8:]]))


def battles(rom, names):
    """monstres, caractéristiques, attaques et formations (02:C17C, C275, C6FF, BC78, CA6A, CE12)"""
    data, c, cols = bytearray(), [], []
    c.append('const FoeData foe_data[%d] = {' % ffmq.N_ENEMIES)
    for i in range(ffmq.N_ENEMIES):
        m = ffmq.Monster(rom, i)
        tiles, at, maps = [np.zeros((8, 8), np.uint8)], {bytes(64): 0}, []
        for st in m.states:
            row = []
            for t in st:
                if t is False or t is None: row.append(0xFFFF if t is False else 0); continue
                k = at.get(t.tobytes())
                if k is None: k = at[t.tobytes()] = len(tiles); tiles.append(t)
                row.append(k)
            maps.append(row)
        # une image « blessé » ne donne que les morceaux qui changent
        flat, prev = [], [0] * len(maps[0])
        for r in maps:
            prev = [b if v == 0xFFFF else v for v, b in zip(r, prev)]
            flat += prev
        o = len(data)
        data += struct.pack('>%dH' % len(flat), *flat)
        t0 = len(data); data += pack4(np.stack(tiles))
        rgb = to_md([tuple(int(v) for v in x) for x in m.pal], [1] * 16)
        cols.append(([(0, 0, 0)] + [tuple(int(x) for x in v) for v in rgb[1:]], np.bincount(np.stack(tiles).ravel(), minlength=16)))
        st = rom.at(2, 0xC275 + 14 * i, 14); lv = rom.at(2, 0xC17C + 3 * i, 3); at_ = rom.at(2, 0xC6FF + 9 * i, 9)
        c.append('    { (const u16 *)(foes_bin + %d), (const u32 *)(foes_bin + %d), %d, %d, %d, %d, { %s },\n      %s, %d, %s, 0x%04X, 0x%02X, %s, { %s }, 0x%02X },' % (
            o, t0, len(tiles), m.w, m.h, len(maps), ', '.join('0x%03X' % (0 if k == 0 else md(tuple(v))) for k, v in enumerate(rgb)),
            q_(names.text(0x64BA0 + 16 * i, 16)), st[0] | st[1] << 8, ', '.join(map(str, st[2:6] + st[8:12])), st[6] << 8 | st[7], st[12],
            ', '.join(map(str, lv)), ', '.join(map(str, at_)), st[13]))
    c.append('};\nconst AttackData attack_data[ATTACKS] = {')
    for i in range(0x40, 0x40 + 0x9C):
        r = rom.at(2, 0xBC78 + 7 * (i - 0x40), 7)
        hits = (r[6] & 3) + 1                                       # 02:997E et 02:8B5A
        acc = 55 + 3 * ((r[3] & 0xC0 | (r[4] & 0xC0) >> 2) >> 4)
        c.append('    { %d, %d, %d, 0x%02X, 0x%02X, %d, 0x%02X, 0x%02X, %d },' % (r[2], r[3] & 0x3F, 6 if hits == 4 else hits, r[0], r[1], (2, 0, 1, 1)[r[5] & 3], r[4] & 0x3F, min(r[6] >> 2, motion.N_FX - 1), acc))
    c.append('};\nconst u8 form_data[][4] = {\n    %s\n};' % ', '.join('{ %d, %d, %d, %d }' % tuple(rom.at(2, 0xCA6A + 4 * i, 4)) for i in range(0xEA)))
    c.append('const u8 group_data[][3] = {\n    %s\n};' % ', '.join('{ %d, %d, %d }' % tuple(rom.at(2, 0xCE12 + 3 * i, 3)) for i in range(0xD0)))
    # plusieurs espèces, une seule palette : couleurs mises en commun (l'autre est aux effets)
    c.append('const MixData mix_data[] = {')
    for k, (luts, pal) in screens.mixes(rom, cols, reduce).items():
        c.append('    { %d, { %s }, { %s } },' % (k, ', '.join('{ %s }' % ', '.join(map(str, t)) for t in luts), ', '.join('0x%03X' % md(x) for x in pal)))
    c.append('    { 255, { { 0 } }, { 0 } }\n};')
    return '\n'.join(c) + '\n', data


def dressing(rom):
    """interface, icônes et fonds de combat -> (C, octets)"""
    data, c = bytearray(), []
    def put(b): data.extend(b); return len(data) - len(b)
    glyphs, ui = screens.interface(rom)
    c.append('const u16 ui_tiles = %d;\nconst u32 *const ui_gfx = (const u32 *)(screens_bin + %d);' % (len(ui), put(pack4(np.stack(ui)))))
    c.append('const u8 glyph_code[] = { %s, 0 };\nconst u32 *const glyph_gfx = (const u32 *)(screens_bin + %d);' % (
        ', '.join(str(k) for k, _ in glyphs), put(pack4(np.stack([g for _, g in glyphs])))))
    px, line, words = screens.icons(rom)
    c.append('const u32 *const icon_gfx = (const u32 *)(screens_bin + %d);\nconst u8 icon_line[64] = { %s };\nconst u16 icon_pal[48] = { %s };' % (
        put(pack4(px)), ', '.join(map(str, line)), ', '.join('0x%03X' % md(x) for x in words)))
    c.append('const BackData back_data[BACKS] = {')
    for tiles, cells, cols in screens.backs(rom):
        rgb = to_md(cols, [1] * 14)
        c.append('    { (const u32 *)(screens_bin + %d), %d, { %s },\n      { %s } },' % (put(pack4(np.stack(tiles))), len(tiles),
                 ', '.join('0x%03X' % x for x in [0] + [md(tuple(v)) for v in rgb] + [0]), ', '.join('0x%04X' % (t | h << 11) for t, h in cells)))
    c.append('};\nconst u8 field_back[20] = { %s };' % ', '.join(map(str, rom.at(1, 0xF437, 20))))
    return '\n'.join(c) + '\n', data


def moves(rom):
    """outils du héros, chiffres et effets des combats -> (C, octets)"""
    data, c, quads = bytearray(), [], {}
    def put(b): data.extend(b); return len(data) - len(b)
    px = motion.tools(rom)
    c.append('const u16 tool_tiles = %d;\nconst u32 *const tool_gfx = (const u32 *)(moves_bin + %d);' % (len(px), put(pack4(px))))
    d = motion.digits(rom); dark = np.array([colorconv.cielab([v * 255 // 31 for v in x])[0] for x in ffmq.Sprites(rom, 0).pal[7]])
    out = np.zeros_like(d); out[d > 0] = screens.WHITE
    for i, t in enumerate(d):                           # contour noir, chiffre blanc
        e = np.bincount(t.ravel(), minlength=8); e[0] = 0; edge = int(t[t > 0][0]) if e.any() else 0
        out[i][t == edge] = screens.BLACK
    c.append('const u32 *const digit_gfx = (const u32 *)(moves_bin + %d);' % put(pack4(out)))
    # états en combat (09:FDAD, tuiles A6 à BA) : aux couleurs 8 à 13 de la palette des effets
    ic = ffmq.tiles3bpp(rom.at(9, 0xFDAD, 24 * 21)); st = np.zeros_like(ic)
    VIOLET, MAGENTA, ORANGE, DARK, BLUE, WHITE = range(8, 14)
    for first, last, m in ((0xA6, 0xAA, {1: VIOLET, 3: VIOLET}), (0xAB, 0xB1, {1: DARK, 4: ORANGE}), (0xB2, 0xB4, {1: DARK, 3: BLUE, 6: WHITE}), (0xB7, 0xB8, {1: DARK, 3: BLUE}), (0xB9, 0xBA, {4: MAGENTA, 5: MAGENTA})):
        for t in range(first - 0xA6, last - 0xA5):
            for a, b in m.items(): st[t][ic[t] == a] = b
    c.append('const u32 *const state_gfx = (const u32 *)(moves_bin + %d);' % put(pack4(st)))
    c.append('const u8 *const act_data = moves_bin + %d;' % put(rom.at(0, 0xF13C, 0x930)))
    used, scripts_, imgs, rows = {}, [], [], []
    for n in range(motion.N_FX):
        at = len(scripts_)
        for a, b in motion.fx_script(rom, n):
            if not a & 0x80:
                if b not in used: used[b] = len(used)
                b = used[b]
            scripts_ += [a, b]
        rgb = to_md([tuple(int(v) for v in x) for x in motion.fx_palette(rom, n)], [1] * 8)
        rows.append('    { %d, { %s } },' % (at, ', '.join('0x%03X' % md(tuple(v)) for v in rgb)))
    c.append('const FxData fx_data[EFFECTS] = {\n%s\n};\nconst u8 fx_script[] = { %s };' % ('\n'.join(rows), ', '.join(map(str, scripts_))))
    for b in used:
        im, q = motion.fx_image(rom, b), []
        for x, y in ((0, 0), (32, 0), (0, 32), (32, 32)):
            z = im[y:y + 32, x:x + 32]
            if not z.any(): q.append(0xFFFF); continue
            raw = pack4(np.stack([z[j:j + 8, i:i + 8] for i in range(0, 32, 8) for j in range(0, 32, 8)]))
            if raw not in quads: quads[raw] = len(quads)
            q.append(quads[raw])
        imgs.append('{ %s }' % ', '.join(map(str, q)))
    c.append('const u32 *const fx_gfx = (const u32 *)(moves_bin + %d);\nconst u16 fx_image[][4] = { %s };' % (put(b''.join(quads)), ', '.join(imgs)))
    print('effets de combat : %d, %d images (%d Ko)' % (motion.N_FX, len(used), len(data) // 1024))
    return '\n'.join(c) + '\n', data


def cloud_maps(rom):
    """Nuages sur les régions inconnues, 64x48 cases : au départ, puis après chacun des trois premiers cristaux (0B:857A).
    C'est la routine du jeu (0B:86EA) qui les décompresse."""
    out = []
    for at in (0xF240, 0xF37C, 0xF538, 0xF6D1):
        c = Cpu(rom.b); c.p = 0x20
        for i, v in enumerate((at & 255, at >> 8, 7, 0, 0x90, 0x7F)): c.ram[0x900 + i] = v
        c.call(0x0B86EA)
        m = bytes(c.ram[0x19000:0x19C00])
        if set(m) - set(range(0x76, 0x80)): raise ValueError('nuages de la carte introuvables')
        out.append(m)
    return out


def world(rom):
    """lieux de la carte du monde -> (C, octets, palette, palette du héros complétée, couleurs du héros)
    Chaque image prend la palette libre ou ce qui reste de celle du héros, selon ce qui l'abîme le moins."""
    places, ims, pal, more_ims, lava = screens.world_icons(rom)
    ims += more_ims
    spr = ffmq.Sprites(rom, 0)
    hero = np.concatenate([spr.hero(f, k) for f in range(4) for k in range(2)])
    hw, hlut = sprite_palette(rom, spr, [], hero)
    free = hw[1:13].count(0)
    unmd = lambda x: (x >> 1 & 7, x >> 5 & 7, x >> 9 & 7)
    fixed = {unmd(x) for x in hw[1:13] if x} | {(0, 0, 0)}
    seen = collections.Counter(p[3] for p in places)            # une ville compte plus qu'un détail vu une fois
    for b in range(len(ims) - len(more_ims), len(ims)): seen[b] = 1
    use = [collections.Counter({int(k): int(n) * seen[b] for k, n in zip(*np.unique(im, return_counts=True)) if k}) for b, im in enumerate(ims)]
    keys = sorted({k for u in use for k in u})
    col = dict(zip(keys, map(tuple, to_md([tuple(int(v) for v in pal[k]) for k in keys], [sum(u[k] for u in use) for k in keys]))))
    lab = {c: colorconv.cielab([colorconv.DAC[v] for v in c]) for c in set(col.values()) | fixed}

    def fit(blocks, own):
        """{couleur: couleur gardée}, erreur"""
        w = collections.Counter()
        for b in blocks:
            for k, n in use[b].items(): w[col[k]] += n
        if own: keep = reduce(w, 15) if w else {}
        else:
            keep = {c: c for c in w if c in fixed}
            rest = {c: n for c, n in w.items() if c not in fixed}
            if rest: keep.update(reduce(rest, free) if free else {c: min(fixed, key=lambda f: float(((lab[f] - lab[c]) ** 2).sum())) for c in rest})
        return keep, sum(float(((lab[c] - lab[keep[c]]) ** 2).sum()) * w[c] for c in w)

    side = [0] * len(ims)                       # 1 : avec le héros
    cost = lambda sd: sum(fit([b for b in range(len(ims)) if sd[b] == v], not v)[1] for v in (0, 1))
    best, moved = cost(side), True
    while moved and best:
        moved = False
        for b in range(len(ims)):
            t = side[:]; t[b] ^= 1; e = cost(t)
            if e < best - 1e-6: best, side, moved = e, t, True
    keep = [fit([b for b in range(len(ims)) if side[b] == v], not v)[0] for v in (0, 1)]
    own = sorted(set(keep[0].values())); more = sorted(set(keep[1].values()) - fixed)
    at = [{c: own.index(c) + 1 for c in own}, {unmd(x): n for n, x in enumerate(hw[:13]) if n and x}]
    at[1][0, 0, 0] = screens.BLACK
    hw = hw[:]
    for c in more: n = hw.index(0, 1); hw[n] = md(c); at[1][c] = n
    data = b''
    for b, im in enumerate(ims):
        lut = np.zeros(64, np.uint8)
        for k in use[b]: lut[k] = at[side[b]][keep[side[b]][col[k]]]
        data += sprite_block(lut[im])
    # la lave du volcan : quatre couleurs de la palette que le volcan n'emploie pas (lieu 0x2A), changées le temps de la scène
    volcano = 25, 5
    near = {b for x, y, f, b, h in places if side[b] == 0 and abs(x - volcano[0]) < 9 and abs(y - volcano[1]) < 7}
    busy = {at[0][keep[0][col[k]]] for b in near for k in use[b]}
    ink = [n for n in range(1, 16) if n not in busy][:4]
    if len(ink) < 4: ink = [n for n in range(1, 16) if n not in {at[0][keep[0][col[k]]] for b in near for k in use[b].most_common(4)}][:4]
    lut = np.zeros(8, np.uint8); lut[[1, 2, 3, 7]] = ink
    for im in lava: data += sprite_block(lut[im])
    c = 'const u8 lava_ink[4] = { ' + ', '.join(map(str, ink)) + ' };\n'
    c += 'const u16 place_blocks = %d, places = %d;\nconst u32 *const place_gfx = (const u32 *)place_bin;\nconst PlaceData place_data[] = {\n    %s\n};\n' % (
        len(ims) + len(lava), len(places), ', '.join('{ %d, %d, %d, %d, %d, %d }' % (p + (2 + side[p[3]],)) for p in places))
    print('lieux dessinés : %d, %d images dont %d avec les couleurs du héros' % (len(places), len(ims), sum(side)))
    return c, data, [0] + [md(x) for x in own] + [0] * (15 - len(own)), hw


def party(rom, areas, spool):
    """héros et compagnons : les six poses de combat (02:E187), avec une palette commune ; les couleurs des compagnons sont prises là où on les rencontre"""
    who = [None, 0x15, None, 0x1C, 0x3A]                # numéros de dialogue de Kaeli, Phoebe et Reuben
    ims = []
    for k, v in enumerate(who):
        if k == 0: pal = ffmq.Sprites(rom, 0).pal[7]
        else:
            a, o = next((a, o) for a in areas for o in a.objects if o.type == 0 and o.motion < 5 and
                        (o.value == v if v is not None else a.id == 18 and o.flag == 0xFE))
            pal = ffmq.Sprites(rom, a.sprites).pal[o.pal]
        ims.append([])
        for f in range(6):
            t = ffmq.tiles3bpp(rom.at(4, rom.word(2, 0xE187 + 2 * (6 * k + f)), 96))
            ims[-1].append((np.block([[t[0], t[1]], [t[2], t[3]]]), pal))
    use = collections.Counter()
    for two in ims:
        for px, pal in two:
            for c, n in zip(*np.unique(px, return_counts=True)):
                if c: use[tuple(int(v) for v in pal[c])] += int(n)
    keys = sorted(use)
    col = dict(zip(keys, map(tuple, to_md(keys, [use[k] for k in keys]))))
    w = collections.Counter()
    for k in keys: w[col[k]] += use[k]
    slots, no = with_black(w, 11); at = []
    for two in ims:
        for px, pal in two:
            lut = np.array([0] + [no[col[tuple(int(v) for v in pal[c])]] if tuple(int(v) for v in pal[c]) in col else 0 for c in range(1, 8)], np.uint8)
            at.append(spool.add(sprite_block(lut[px])))
        # changé en pierre : de dos, en gris
        px, pal = two[3]; grey = [min(range(len(slots)), key=lambda i: sum((a - v) ** 2 for a in slots[i])) + 1 for v in (1, 4, 7)]
        lut = np.array([0] + [grey[0 if l < 60 else 1 if l < 150 else 2] for l in (sum(int(v) * 8 * w for v, w in zip(pal[c], (3, 6, 1))) / 10 for c in range(1, 8))], np.uint8)
        at.append(spool.add(sprite_block(lut[px])))
    words = [0] + [md(c) for c in slots] + [0] * (11 - len(slots)) + [0x0CE] + INK
    return 'const u32 *const party_gfx[35] = { %s };\nconst u16 party_pal[16] = { %s };' % (
        ', '.join('(const u32 *)(sprites_bin + %d)' % x for x in at), ', '.join('0x%03X' % x for x in words))


def q_(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('?', '\\?') + '"'


def main():
    args = [a for a in sys.argv[1:] if a[:2] != '--']
    if len(args) != 1: sys.exit(__doc__)
    with open(args[0], 'rb') as f: data, what = revision.to_11(f.read())
    print('ROM : ' + what)
    rom = ffmq.Rom(data)
    if len(rom.b) != ffmq.SIZE: sys.exit('ROM: %d bytes instead of %d' % (len(rom.b), ffmq.SIZE))
    if rom.word(1, 0xA5E0) != 0x200 or rom.word(1, 0xA638) != 0x1E00:
        sys.exit(tr("the tables of this ROM are not where they should be: it was modified, and the converter cannot read it",
                    "les tables de cette ROM ne sont pas à leur place : elle a été modifiée, le convertisseur ne peut pas la lire"))
    out = os.path.join(ROOT, 'src')
    os.makedirs(os.path.join(out, 'bin'), exist_ok=True)
    flags = rom.b[0x653A4:0x653C4]
    names = scripts.Names(rom)
    tele = ffmq.teleporters(rom)
    maps = [ffmq.Map(rom, i) for i in range(ffmq.N_MAPS)]
    areas = [ffmq.Area(rom, i) for i in range(ffmq.N_AREAS)]
    bgs = [(0, 0, 0, 0)] + [tuple(rom.at(0x0B, 0x844F + 4 * i, 4)) for i in range(36)]
    pool, spool = Pool(), Pool()

    def resolve(n, t):
        """(numéro, type) -> (zone, x, y, direction, lieu, empile la position, revient)"""
        if t == 3: return 0, 0, 0, 0, 0, 0, 1
        kind = {0: 0, 4: 0, 1: 1, 2: 2, 5: 2, 6: 6}.get(t)
        if kind is None or n >= len(tele[kind]): return None
        a, x, y, d, loc = tele[kind][n]
        if a >= ffmq.N_AREAS: return None
        return a, x, y, d, loc, 2 if t == 5 else 1 if t == 2 else 0, 0

    # 1. cartes
    extra = collections.defaultdict(set)
    for a in areas:
        b = bgs[a.bg]
        if a.bg and b[0] & 7 in (3, 4, 5): extra[a.map].add(b[1] & 127)
    extra[0] |= set(range(0x76, 0x7F))                  # les nuages de la carte du monde
    clouds = [pool.add(c) for c in cloud_maps(rom)]
    place_c, place_b, place_pal, hero_pal = world(rom)
    glows, live = collections.defaultdict(set), collections.defaultdict(dict)
    for a in areas:
        glows[a.map] |= set(motion.glow_tracks(rom, a, 0))
        t = motion.tile_tracks(rom, a.raw[3] >> 4)
        if t: live[a.map][a.raw[3] >> 4] = t
    # 0B:8223 : le mode de mélange de la zone. 3 : second plan à demi éclairé (pièces sombres, gouffres), 6 : premier plan, 5 : brume
    DIM = {3: 1, 6: 2, 5: 3}
    done, view, mists = [], {}, {}
    def swaps(n):                                       # 01:B743 : des blocs en remplacent d'autres
        p, out = 0xBD78 + rom.word(6, 0xBD62 + 2 * n), {}
        while rom.at(6, p, 1)[0] != 0xFF: a, b = rom.at(6, p, 2); out[a & 127] = b & 127; p += 2
        return out
    def steam(a):                                       # brume qu'on peut arrêter : (drapeau, bloc de brume)
        b = bgs[a.bg]
        for flag, v, act in ffmq.area_actions(rom, a.id):
            if act == 0x23 and b[0] >> 4 == 5 and b[1] & 127 in swaps(v): return flag, swaps(v)[b[1] & 127]
    def layers(a, palette=None, on=False):
        b = bgs[a.bg]; mode, kind = b[0] >> 4, b[0] & 7
        dim = DIM.get(mode, 0) if a.bg else 0
        block = b[1] & 127 if a.bg and kind in (3, 4, 5) else None
        if dim == 3 and steam(a):
            if on: block = steam(a)[1]
            else: dim = 0
        key = a.map, palette, dim, block if dim else None, dim and kind == 1
        if key not in view:
            m = maps[a.map] if palette is None else ffmq.Map(rom, a.map, palette)
            w = Layers(m, dim, block)
            behind = [int(c) for c in np.unique(m.cells & 127)] if dim and kind == 1 else ()
            view[key] = len(done)
            done.append(build_map(w, pool, sorted(extra[a.map]) if not dim else [block] if block is not None else [], 3 if a.map else 2, sorted(glows[a.map]), live[a.map], behind))
            if block is not None: mists[view[key]] = mist(m, block)
        return view[key]
    for a in areas: layers(a)
    print('cartes : %d, %d tuiles au plus' % (len(done), max(d['n'] for d in done)))
    vram = max(d['n'] for d in done)

    # point d'arrivée de chaque zone (menu START) : 1er téléporteur qui y mène, sinon 1re case libre
    spawn = {}
    for t in (0, 1, 2, 6):
        for a, x, y, f, _ in tele[t]:
            if a and a < ffmq.N_AREAS and x < maps[areas[a].map].w and y < maps[areas[a].map].h: spawn.setdefault(a, (x, y, f))
    for a in areas:
        if a.id not in spawn:
            m = maps[a.map]
            free = np.argwhere(m.prop[m.cells & 127, 0] & 7 != 7)
            y, x = free[len(free) // 2] if len(free) else (1, 1)
            spawn[a.id] = (int(x), int(y), 2)

    # 2. zones
    # rythme des sprites, en images : bits 4-7 du second octet de 0B:87E4
    pace = lambda o: 6 if o.attr >> 4 & 3 == 3 else 12 if o.attr & 0x40 else 0
    def lines(a, d): return [w for l in d['pal'].words + ([] if a.map else [place_pal]) for w in l]

    c_areas, c_objs, c_exits, c_gfx, c_pose, stats = [], [], ffmq.exit_table(rom), [], [], collections.Counter()
    c_alts, c_live, c_glow = [], [], []
    for a in areas:
        no = layers(a)
        m, d = maps[a.map], done[no]
        spr = ffmq.Sprites(rom, a.sprites if a.sprites != 0xFF and a.sprites < 0x35 else 0)
        if a.bg and bgs[a.bg][0] >> 4 == 5 and not steam(a): spr.pal = (spr.pal + mists[no]) / 2         # la brume couvre aussi les personnages
        objs = a.objects[:MAX_OBJ]
        shown = objs
        hero = np.concatenate([spr.hero(f, s) for f in range(4) for s in range(2)])
        sg = motion.glow_tracks(rom, a, 1)
        # un personnage peut emprunter une palette du décor si elle lui va, sauf là où le décor change de couleurs
        lent, fixed = {}, not steam(a) and not any(act == 0x24 for _, _, act in ffmq.area_actions(rom, a.id)) and a.id
        moving = {k for k in d['pal'].glow.values()}
        bgw = [[(w >> 1 & 7, w >> 5 & 7, w >> 9 & 7) for w in l] for l in d['pal'].words]
        spare = [[] if a.bg and bgs[a.bg][0] & 7 in (2, 6) else [i for i in range(1, 16) if not w[i] and not any(w[i:])] for w in d['pal'].words]      # le second plan vient d'une autre carte : on n'y touche pas
        if fixed: lent = lend(spr, [o for o in shown if not (o.pal == 5 and sg)], hero, bgw, spare, moving, {o.pal for o in shown if o.motion == 53 and a.id in (22, 42, 64, 89)})        # les salles des cristaux
        cast = [sum(1 << i for i in s if w[i] != (0, 0, 0)) for s, w in zip(spare, bgw)] + [0] * (3 - len(bgw))
        mixes = []                                      # 01:8E86 ; prop 0x7x : le héros s'y enfonce
        if a.bg and bgs[a.bg][0] >> 4 in (1, 3) and any(m.prop[c & 127][0] & 0x70 == 0x70 for c in np.unique(m.cells)):
            tints = [None] + [v for _, v, act in ffmq.area_actions(rom, a.id) if act == 0x24]
            mixes = [blend(spr, m if v is None else ffmq.Map(rom, a.map, v), bgs[a.bg][1] & 127, bgs[a.bg][0] >> 4 == 3) for v in tints]
        words, lut = sprite_palette(rom, spr, [o for o in shown if (o.sprite, o.motion, o.pal) not in lent], hero, sorted(sg), mixes)
        if a.id == 0: words = hero_pal
        g0, gfx, tiles = len(c_gfx), {}, 0
        hero_at = [spool.add(sprite_block(lut[7][spr.hero(f, s)])) for f in range(4) for s in range(2)]
        c_gfx.append((hero_at, 8, 3, 0xFFFF))
        o0 = len(c_objs)
        for o in objs:
            g = 0xFF
            if o in shown:
                k = (o.sprite, o.motion, o.pal, 0 if o.motion < 5 else o.facing, o.motion < 5 or pace(o) > 0)
                if k not in gfx:
                    n = 8 if o.motion < 5 else 1
                    im = [spr.object(o, f, s) for f in range(4) for s in range(2)] if n == 8 else [spr.object(o)]
                    if n == 1 and (o.motion == 36 or pace(o)): im.append(spr.object(o, (o.facing + 1) & 7)); n = 2          # coffre ouvert, ou seconde image d'un monstre
                    gfx[k] = len(gfx) + 1
                    loan = lent.get((o.sprite, o.motion, o.pal))
                    at = [spool.add(sprite_block((loan[2] if loan else lut[o.pal])[i])) for i in im]
                    stats['palettes empruntées'] += bool(loan)
                    gest = 0xFFFF
                    if o.motion == 0 and o.sprite >= 36:    # les compagnons ont en plus neuf poses, à la suite de leurs pas (01:BC35 à BD63)
                        base = o.sprite * 4 - 0x90
                        im = [np.block([[spr.px[(base + t) % 512], spr.px[(base + t + 1) % 512]], [spr.px[(base + t + 2) % 512], spr.px[(base + t + 3) % 512]]]) for t in (0x10, 0x14, 0x18, 0x14, 0x1C, 0x20, 0x24, 0x28, 0x2C)]
                        im[1] = im[1][:, ::-1]
                        if all(i.any() for i in im):
                            p = tuple(spool.add(sprite_block((loan[2] if loan else lut[o.pal])[i])) for i in im)
                            if p not in c_pose: c_pose.append(p)
                            gest = c_pose.index(p)
                    c_gfx.append((at + [at[0]] * (8 - n), n, loan[1] if loan else 3, gest)); tiles += 4 * n
                g = gfx[k]
            c_objs.append((min(o.x, 63), min(o.y, 63), o.type, g, o.facing, o.layer, int(o.solid), int(o.motion < 5), int(o.push), int(o.top), o.flag, o.value, pace(o), int(o.motion < 5 and not o.attr >> 6), o.speed))
        e0 = a.first_exit
        b = bgs[a.bg]
        mode, kind = b[0] >> 4, b[0] & 7
        back = 0
        if a.bg:
            if kind in (3, 4, 5): back = 1
            elif kind == 1 and not b[1] & 0x80: back = 2
            elif kind in (2, 6): back = 3
        if not a.id: back = 4                           # les nuages
        words = [md(w) for l in bgw for w in l] + ([] if a.map else place_pal) + words          # bgw : le décor, et les couleurs ajoutées pour les personnages
        def legs(n, words):
            k, px, e = wet_legs(mixes[n], words, moving)
            print('eau : zone %d, palette %d, écart %.4f' % (a.id, k, e))
            return spool.add(px), k
        wet = legs(0, words) if mixes else (0, 255)
        bm = 0
        if back == 3 and b[1] & 63 < ffmq.N_MAPS:       # le dessin d'une autre carte
            bm = next((v for k, v in view.items() if k[0] == b[1] & 63), None)
            if bm is None: bm = view[b[1] & 63, None, 0, None, 0] = len(done); done.append(build_map(Layers(maps[b[1] & 63]), pool))
        l0, w0 = len(c_live), len(c_glow)
        c_live += d['live'].get(a.raw[3] >> 4, [])
        track = lambda at, t: c_glow.append((at, t[0], len(t[1]), [md(tuple(colorconv.nearest(tuple(v * 255 // 31 for v in x)))) for x in t[1]]))
        for k, t in motion.glow_tracks(rom, a, 0).items():
            if k in d['pal'].glow: track(d['pal'].glow[k], t)
        for k, t in sg.items():
            if ('glow', k) in lut: track(lut['glow', k], t)
        way = ((0, 1), (-1, 0), (0, -1), (1, 0))[b[3] & 3] if a.bg and kind == 4 else (0, 0)    # 0B:8659 : le second plan défile
        c_areas.append(dict(live=(l0, len(c_live) - l0), glow=(w0, len(c_glow) - w0), flow=(b[2], *way), ink=(lut[7], lut[6]), cast=cast, map=no, wet=wet, name=a.name, words=words, g0=g0, ng=len(gfx) + 1, o0=o0, no=len(c_objs) - o0,
                            e0=e0, ne=len(c_exits) - e0, back=back, arg=(b[1] & 127) if back == 1 else bm,
                            px=b[2] if back == 2 else 0, py=b[3] if back == 2 else b[2] if back == 3 else 0, mode=mode, spawn=spawn[a.id], fight=a.raw[4] & 31, turn=(a.raw[7] >> 6) + 1))
        vram = max(vram, d['n'] + 32 + tiles)
        if steam(a) and a.bg and bgs[a.bg][0] >> 4 == 5:
            n = layers(a, None, True); veil = to_md([mists[n]], [1])[0]
            half = lambda w: sum(((w >> k & 7) + veil[i] + 1) // 2 << k for i, k in enumerate((1, 5, 9)))
            c_alts.append((a.id, steam(a)[0], n, wet, lines(a, done[n]) + [0] + [half(w) for w in words[-15:-3]] + INK))
        for i, (flag, v) in enumerate((flag, v) for flag, v, act in ffmq.area_actions(rom, a.id) if act == 0x24):     # 0x24 : autres couleurs une fois un drapeau levé
            n = layers(a, v); other = lines(a, done[n]) + words[-16:]
            c_alts.append((a.id, flag, n, legs(i + 1, other) if mixes else wet, other))
        stats['personnages et objets'] += len(objs)
    print('VRAM : %d tuiles au plus pour le décor et les sprites' % vram)

    # 3. carte du monde : 56 lieux reliés par des chemins
    pos = [tuple(rom.at(7, 0xF7C3 + 2 * i, 2)) for i in range(57)]
    nodes, steps = [dict(x=0, y=0, dst=[0] * 4, st=[0] * 4, go=0, open=0, flags=[0] * 4, name='')], bytearray(b'\0')
    for i in range(1, 57):
        p, dst, st = rom.word(7, 0xF011 + 2 * (i - 1)), [], []
        for j in range(4):
            q = rom.at(7, p, 1)[0]; p += 1
            dst.append(q if q < 57 else 0); st.append(len(steps) if q else 0)
            if q:
                while rom.at(7, p, 1)[0] > 0x7F: steps.append(rom.at(7, p, 1)[0]); p += 1
                steps.append(0)
        n, t = rom.at(7, 0xEFA1 + 2 * (i - 1), 2)
        go = resolve(n, t) if i > 0x14 and t in (0, 1, 2, 6) else None
        if i > 0x14 and t == 8:
            r = scripts.tile_teleporter(rom, flags, names, n) if n < 0x50 else None
            go = resolve(*r) if r else None
        if go and (go[6] or go[0] == 0): go = None
        name = names.location(rom.at(7, 0xEE84 + 5 * i, 1)[0]).strip() if i > 0x14 else 'Battlefield'
        nodes.append(dict(x=pos[i][0], y=pos[i][1], dst=dst, st=st, go=n | t << 8, open=int(i < 0x15 or bool(go)), flags=list(rom.at(7, 0xEE84 + 5 * i + 1, 4)), name=name))
    print('lieux de la carte du monde : %d, dont %d où l\'on peut entrer' % (56, sum(n['open'] for n in nodes[1:])))

    battle_c, foes = battles(rom, names)
    battle_c += party(rom, areas, spool) + '\n'
    screen_c, screen_b = dressing(rom)
    move_c, move_b = moves(rom)
    title_c, title_b = title.convert(rom.b, lambda L, w: [md(c) for c in colorconv.convert([colorconv.snes_rgb(v) for v in L], w, group=[w])])
    bank = music.Bank(rom); songs = music.build_music(bank); effects, sounds = music.build_sfx(bank)
    print('musiques : %d (%d Ko), bruitages : %d (%d Ko)' % (music.SONGS - 1, len(songs) // 1024, sum(1 for _, n in sounds if n), len(effects) // 1024))
    # 4. fichiers
    w = lambda f, s: open(os.path.join(out, f), 'w', encoding='ascii', newline='\n').write(s)
    for f, b in (('world.bin', pool.data), ('sprites.bin', spool.data), ('foes.bin', foes), ('screens.bin', screen_b), ('place.bin', place_b), ('moves.bin', move_b), ('title.bin', title_b), ('music.bin', songs), ('sfx.bin', effects),
                 ('script.bin', rom.at(3, 0x8000, 0x8000)), ('zones.bin', rom.at(6, 0xB800, 0x800)), ('start.bin', rom.at(12, 0xD0B0, 0x340) + rom.at(1, 0x8000, 0x100))):
        open(os.path.join(out, 'bin', f), 'wb').write(bytes(b) + b'\0' * (len(b) & 1))
    w('data.s', '    .section .rodata\n' + ''.join('    .align 2\n    .globl %s\n%s:\n    .incbin "src/bin/%s.bin"\n' % (n + '_bin', n + '_bin', n)
                                                      for n in ('world', 'sprites', 'foes', 'script', 'zones', 'start', 'screens', 'place', 'moves', 'title'))
      # tout à la fin de la ROM : la mémoire de sauvegarde recouvre ce qui dépasse 2 Mo pendant une écriture
      + '    .section .rodata_bin\n' + ''.join('    .balign 256\n    .globl %s\n%s:\n    .incbin "src/bin/%s.bin"\n' % (n + '_bin', n + '_bin', n) for n in ('music', 'sfx')))
    c = ['/* fait par tools/convert.py : ne pas modifier */\n#include "world.h"\nextern const u8 world_bin[], sprites_bin[], foes_bin[], screens_bin[], place_bin[], moves_bin[], title_bin[];']
    c.append('const MapData map_data[%d] = {' % len(done))
    for d in done:
        c.append('    { %d, %d, %d, %d, world_bin + %d, (const u32 *)(world_bin + %d), (const u16 *)(world_bin + %d), (const u16 *)(world_bin + %d), world_bin + %d },' %
                 (d['w'], d['h'], d['n'], d['loop'], d['cells'], d['tiles'], d['meta'], d['meta_b'], d['prop']))
    c.append('};\nconst u8 *const cloud_data[4] = { %s };' % ', '.join('world_bin + %d' % v for v in clouds))
    c.append('const GfxData gfx_data[] = {')
    for at, n, k, q in c_gfx: c.append('    { { %s }, %d, %d, %d },' % (', '.join('(const u32 *)(sprites_bin + %d)' % x for x in at), n, k, q))
    c.append('};\nconst u32 *const pose_gfx[][9] = {')
    for at in c_pose: c.append('    { %s },' % ', '.join('(const u32 *)(sprites_bin + %d)' % x for x in at))
    c.append('};\nconst ObjData obj_data[] = {')
    for o in c_objs: c.append('    { %s },' % ', '.join(map(str, o)))
    c.append('};\nconst ExitData exit_data[] = {')
    for e in c_exits: c.append('    { %s },' % ', '.join(map(str, e)))
    c.append('};\nconst AreaData area_data[AREAS] = {')
    for i, a in enumerate(c_areas):
        c.append('    { %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, (const u32 *)(sprites_bin + %d), %d, { %s }, { %s },\n      { %s } },' % (
            a['map'], a['name'], areas[i].raw[5] & 31, a['g0'], a['ng'], a['o0'], a['no'], a['e0'], a['ne'], areas[i].raw[6] & 31, a['back'], a['arg'], a['px'], a['py'], a['mode'], *a['spawn'], a['fight'], a['turn'], *a['live'], *a['glow'], *a['flow'], *a['wet'], ', '.join(map(str, a['cast'])), ', '.join('{ %s }' % ', '.join(map(str, t)) for t in a['ink']),
            ', '.join('0x%03X' % x for x in a['words'])))
    q = lambda s: '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n').replace('\f', '\\f').replace('?', '\\?') + '"'
    c.append('};\nconst AltData alt_data[] = {')
    for z, flag, n, wet, words in c_alts: c.append('    { %d, %d, %d, (const u32 *)(sprites_bin + %d), %d, { %s } },' % (z, flag, n, *wet, ', '.join('0x%03X' % x for x in words)))
    c.append('    { 255, 0, 0, NULL, 255, { 0 } }\n};')
    for k, t in (('a', 0), ('b', 1), ('c', 2), ('d', 6)):
        c.append('const TeleData tele_%s[] = {\n    %s\n};' % (k, ', '.join('{ %d, %d, %d, %d, %d }' % r for r in tele[t])))
    c.append('const LiveData live_data[] = {\n    %s\n    { 0 }\n};' % ' '.join('{ %d, %d, %d, (const u32 *)(world_bin + %d) },' % t for t in c_live))
    c.append('\n'.join('static const u16 glow_%d[] = { %s };' % (i, ', '.join('0x%03X' % x for x in t[3])) for i, t in enumerate(c_glow)))
    c.append('const GlowData glow_data[] = {\n    %s\n    { 0 }\n};' % ' '.join('{ %d, %d, %d, glow_%d },' % (*t[:3], i) for i, t in enumerate(c_glow)))
    c.append('const char *const place_name[] = { %s };' % ', '.join(q(names.location(i)) for i in range(0x25)))
    c.append('const char *const item_name[256] = { %s };' % ', '.join(q(names.item(i)) if i < 0xDF else '""' for i in range(256)))
    c.append('const u8 place_names = 0x25;\nconst u8 step_data[] = { %s };' % ', '.join(map(str, steps)))
    c.append('const NodeData node_data[NODES] = {')
    for n in nodes:
        c.append('    { %d, %d, { %s }, { %s }, { %s }, %d, 0x%04X, %s },' % (n['x'], n['y'], ', '.join(map(str, n['dst'])), ', '.join(map(str, n['st'])),
                                                                               ', '.join(map(str, n['flags'])), n['open'], n['go'], q(n['name'])))
    c.append('};')
    size = lambda t, k: ', '.join(str(t.get(i, 0)) for i in range(k))
    c.append('const u8 op_size[48] = { %s };\nconst u8 op5_size[256] = { %s };' % (size(scripts.SIZE1, 48), size(scripts.SIZE5, 256)))
    signs = [(scripts.CHARS.get(i) or '~')[0] for i in range(128, 256)]; signs[0x58], signs[0x55] = '`', '^'
    c.append('const char char_map[129] = "%s";' % ''.join('\\"' if ch == '"' else ch for ch in signs))
    c.append('const u8 name_grid[78] = { %s };' % ', '.join(str(v) for v in rom.at(3, 0xA37C, 156)[0::2]))
    c.append(battle_c + screen_c + place_c + move_c + title_c)
    c.append('const u32 sfx_pos[SFX] = { %s };\nconst u16 sfx_len[SFX] = { %s };' % (', '.join(str(p) for p, _ in sounds), ', '.join(str(n) for _, n in sounds)))
    w('data.c', '\n'.join(c))
    for k, v in sorted(stats.items()): print('%s : %d' % (k, v))
    print('données : %d Ko' % ((len(pool.data) + len(spool.data) + len(foes) + 0x8000) // 1024))

    if '--png' in sys.argv:
        from PIL import Image
        z = os.path.join(ROOT, 'out', 'zones'); os.makedirs(z, exist_ok=True)
        for i, a in enumerate(c_areas):
            d, m = done[a['map']], maps[a['map']]
            rgb = np.zeros((8, 8, 3), np.uint8)
            for p, k in d['pal'].line.items():
                for j in range(8):
                    v = d['pal'].words[k][d['pal'].lut[p][j]]
                    rgb[p, j] = [colorconv.DAC[v >> 1 & 7], colorconv.DAC[v >> 5 & 7], colorconv.DAC[v >> 9 & 7]]
            Image.fromarray(m.render(rgb)).save(os.path.join(z, 'zone%02X_%s.png' % (i, ''.join(ch for ch in names.location(a['name']) if ch.isalnum()))))
        print('images : out/zones/')


if __name__ == '__main__': main()
