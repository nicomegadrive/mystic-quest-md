"""Ce qui habille les écrans : police et cadres, icônes des objets, lieux de la carte du monde, fonds des combats.
Adresses lues dans le désassemblage de ffmq-info : 00:8EC4 (police, icônes), 00:AACF (cadres), 01:E641 et E76B (carte du monde),
02:DFE8 à E536 (fonds de combat)."""
import collections, itertools
import numpy as np
import colorconv, ffmq
from scripts import CHARS

BLACK, BOX, WHITE, GOLD = 13, 14, 15, 12        # couleurs du texte dans la palette des sprites (GOLD : combats et menus)
N_BACKS = 36


def font(rom):
    """les 256 signes de l'interface (07:8030, 2 bits par point, rangés par lignes de 32), avec les couleurs du texte"""
    b = np.frombuffer(rom.at(7, 0x8030, 0x1000), np.uint8).reshape(8, 8, 32, 2).transpose(0, 2, 1, 3).reshape(256, 8, 2)
    bits = np.unpackbits(b[..., None], axis=-1)
    return np.array([0, BOX, WHITE, BLACK], np.uint8)[bits[:, :, 0] | bits[:, :, 1] << 1]


# cadre (coins haut-gauche, bas-gauche, haut-droite, bas-droite, bord, haut), AUTO, MANUAL, LEV, WHITE, BLACK, WIZARD
UI = [0xF7, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x4D, 0x4E, 0x4F] + list(range(0x50, 0x5C))


def naming(f):
    """saisie du nom : END, le point jaune, et un coin du curseur"""
    gold = lambda t: np.where(t == WHITE, GOLD, t)
    corner = np.zeros((8, 8), np.uint8); corner[0, 1:6] = corner[1, :6] = corner[2, :3] = corner[3:6, :2] = GOLD
    dot = np.where((f[0xF6] == WHITE) | (f[0xF6] == BLACK), GOLD, f[0xF6])
    return [gold(f[k]) for k in (0x47, 0x48, 0x49)] + [dot, corner]


def interface(rom):
    """(signes ASCII [(code, image)], images de UI puis 9 morceaux de jauge)"""
    f = font(rom)
    ascii_ = {v: k for k, v in CHARS.items() if len(v) == 1 and k >= 0x80 and k != 0xD4 and v > ' '}
    ascii_['~'], ascii_['`'], ascii_['^'] = 0x3F, 0xD8, 0xD5       # petite flèche vers le bas, points de suspension, point et guillemet
    gauge = []
    for n in range(9):                          # n points pleins sur 8
        g = np.full((8, 8), BOX, np.uint8); g[1:7] = BLACK; g[2:6, :n] = GOLD; g[2, :n] = WHITE
        gauge.append(g)
    return sorted((ord(c), f[k]) for c, k in ascii_.items()), [np.where(f[k] == 0, BLACK, f[k]) for k in UI[:6]] + [f[k] for k in UI[6:]] + gauge + naming(f)      # cadres sans trou : le décor du second plan passerait au travers


def icons(rom):
    """64 icônes de 2x2 tuiles (04:8000) et leurs 6 palettes, rangées par deux : les couleurs sont exactes"""
    px, kind = ffmq.tiles3bpp(rom.at(4, 0x8000, 24 * 256)), rom.at(4, 0x9800, 64)
    pals = [ffmq.bgr555(rom.at(7, 0xD8E4 + 16 * k, 16)) for k in range(6)]
    out, line = [], []
    for n in range(64):
        p, t = min(kind[n] >> 2, 5), (n >> 3) * 32 + (n & 7) * 2
        q = px[[t, t + 1, t + 16, t + 17]]
        out.append(q + (q > 0) * 7 * (p & 1)); line.append(p >> 1)
    words = []
    for k in range(3):
        rgb = [tuple(int(v) for v in c) for p in (2 * k, 2 * k + 1) for c in pals[p][1:]]
        words += [(0, 0, 0)] + [tuple(colorconv.nearest(tuple(v * 255 // 31 for v in c))) for c in rgb] + [(0, 0, 0)]
    return np.concatenate(out), line, words


def world_icons(rom):
    """Lieux de la carte : [(x, y, drapeau, image, miroir)], images 16x16 en numéros de couleur (palette * 8 + couleur), couleurs"""
    px, k, t = np.zeros((512, 8, 8), np.uint8), 0, 0x100
    while True:                                 # 01:E95E : tuile, miroirs
        v = rom.at(1, 0xE95E + k, 1)[0]; k += 1
        if v == 0xFF: break
        if t >= 0x160: raise ValueError('table des lieux de la carte introuvable')
        q = ffmq.tiles3bpp(rom.at(4, 0xF5A0 + 24 * (v & 63), 24))[0]
        if v & 0x80: q = q[:, ::-1]
        if v & 0x40: q = q[::-1]
        px[t] = q; t += 1
    q = ffmq.tiles3bpp(rom.at(7, 0xDDC4, 24 * 0x90)); px[0x160:0x1E8] = q[:0x88]; px[0x1F0:0x1F8] = q[0x88:]
    pal = np.concatenate([ffmq.bgr555(rom.at(7, 0xD824 + 16 * v, 16)) for v in rom.at(1, 0xE83F, 7)])
    out, ims, at = [], [], {}
    for i in range(255):
        y, x, f, t, a = rom.at(7, 0xEB44 + 5 * i, 5)
        if y & 0x80: break
        b, p = (a & 1) << 8 | t, a >> 1 & 7
        if (b, p) not in at:
            im = np.block([[px[b], px[b + 1]], [px[(b + 16) & 511], px[(b + 17) & 511]]])
            at[b, p] = len(ims); ims.append(im + (im > 0) * 8 * p)
        out.append((x, y, f, at[b, p], a >> 6 & 1))
    block = lambda b: np.block([[px[b], px[b + 1]], [px[(b + 16) & 511], px[(b + 17) & 511]]])
    more = [im + 0 for im in map(block, (0x140, 0x142))]        # 01:F706 : le rocher qui roule
    return out, ims, pal, more, [block(b) for b in (0x160, 0x162, 0x164, 0x166)]       # 07:EE65 : la lave du volcan


def backs(rom):
    """Fonds de combat : 16 blocs qui se répètent en haut, 1 bloc pour le sol. [(images, 17 * 4 cases (image, miroir), 14 couleurs)]"""
    px, out = ffmq.tiles3bpp(rom.at(0x0C, 0xD785, 24 * 256)), []
    for i in range(N_BACKS):
        a, b, c = rom.at(0x0C, 0xF715 + 3 * i, 3)
        pals = [ffmq.bgr555(rom.at(0x0C, 0xF285 + o, 16)) for o in (16 * c, b & 0xF0)]
        tiles, at, cells = [np.zeros((8, 8), np.uint8)], {bytes(64): 0}, []
        for n in list(rom.at(0x0C, 0xF425 + 16 * a, 16)) + [b & 15]:
            e = rom.at(0x0C, 0xEF85 + 6 * n, 6)
            for k in range(4):
                f = e[4] >> (6 - 2 * k) & 3; q = px[e[k]]; q = q + (q > 0) * 7 * (f & 1)
                key = q.astype(np.uint8).tobytes()
                if key not in at: at[key] = len(tiles); tiles.append(q)
                cells.append((at[key], f >> 1))
        out.append((tiles, cells, [tuple(int(v) for v in x) for p in pals for x in p[1:]]))
    return out


def mixes(rom, foes, reduce):
    """Formations de plusieurs espèces : une palette pour toutes. foes[n] : (16 couleurs MD, poids) -> {formation: (tables de 16, palette)}"""
    out = {}
    for i in range(0xEA):
        ids = [v & 0x7F for v in rom.at(2, 0xCA6A + 4 * i, 3) if v != 0xFF]
        if len(set(ids)) < 2: continue
        w = collections.Counter()
        for k in set(ids):
            for c in range(1, 16):
                if foes[k][1][c]: w[foes[k][0][c]] += int(foes[k][1][c])
        keep = reduce(w, 15); slots = sorted(set(keep.values()))
        luts = [[0] + [slots.index(keep[foes[k][0][c]]) + 1 if foes[k][1][c] else 0 for c in range(1, 16)] for k in ids]
        out[i] = luts, [(0, 0, 0)] + slots + [(0, 0, 0)] * (15 - len(slots))
    return out
