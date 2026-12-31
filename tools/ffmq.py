"""Lecture de la ROM SNES de Final Fantasy Mystic Quest (US).
Formats d'après FFMQRando (wildham0, licence MIT) et les routines du désassemblage de ffmq-info (domaine public).
"""
import hashlib, zlib
import numpy as np

SIZE = 0x80000
N_MAPS, N_AREAS = 0x2C, 108


class Rom:
    def __init__(self, data):
        if len(data) % 0x8000 == 512: data = data[512:]
        self.b = bytes(data)

    def at(self, bank, addr, n):
        o = bank * 0x8000 + (addr & 0x7FFF)
        r = self.b[o:o + n]
        if len(r) != n: raise ValueError('lecture hors de la ROM en %02X:%04X' % (bank, addr))
        return r

    def word(self, bank, addr):
        r = self.at(bank, addr, 2)
        return r[0] | r[1] << 8


def bgr555(raw):
    w = np.frombuffer(raw, '<u2').astype(int)
    return np.stack([w & 31, w >> 5 & 31, w >> 10 & 31], -1)


def tiles3bpp(raw):
    """24 octets par tuile : 2 plans entrelacés puis 1 plan seul -> (n, 8, 8) indices 0-7"""
    a = np.frombuffer(raw, np.uint8).reshape(-1, 24)
    p = np.stack([a[:, 0:16:2], a[:, 1:16:2], a[:, 16:24]], 0)
    bits = np.unpackbits(p[..., None], axis=-1)
    return (bits[0] | bits[1] << 1 | bits[2] << 2).astype(np.uint8)


def unpack_map(rom, bank, addr, size):
    """LZ de FFMQ (0B:8669) : deux flux, commandes et octets littéraux"""
    o = bank * 0x8000 + (addr & 0x7FFF)
    b, c = rom.b, o + 2
    lit = c + (b[o] | b[o + 1] << 8)
    out = bytearray()
    while b[c]:
        cmd = b[c]; c += 1
        n = cmd & 15
        if n: out += b[lit:lit + n]; lit += n
        k = cmd >> 4
        if k:
            s = len(out) - b[c] - 1; c += 1
            if s < 0: raise ValueError('carte %02X:%04X : référence avant le début' % (bank, addr))
            for i in range(k + 2): out.append(out[s + i])
        if len(out) > size + 256: break
    if len(out) < size: raise ValueError('carte %02X:%04X : %d octets sur %d' % (bank, addr, len(out), size))
    return bytes(out[:size])


class Map:
    def __init__(self, rom, i, palette=None):
        a = rom.at(0x0B, 0x8CD9 + 10 * i, 10)
        self.id, self.tileset, self.palette, self.rows = i, a[0] & 15, a[1] if palette is None else palette, list(a[2:])
        self.w, self.h = rom.at(0x0B, 0x8540 + 2 * (a[0] >> 4), 2)
        p = rom.at(0x0B, 0x8735 + 3 * i, 3)
        self.cells = np.frombuffer(unpack_map(rom, p[2], p[0] | p[1] << 8, self.w * self.h), np.uint8).reshape(self.h, self.w)
        t = self.tileset
        self.meta = np.frombuffer(rom.at(6, 0x8000 + 0x200 * t, 0x200), np.uint8).reshape(128, 4)
        self.flip = np.frombuffer(rom.at(6, 0xA000 + 0x80 * t, 0x80), np.uint8)
        self.prop = np.frombuffer(rom.at(6, 0xA800 + 0x100 * t, 0x100), np.uint8).reshape(128, 2)
        px, pal = [], []
        for r in self.rows:
            if r & 0x80: px.append(np.zeros((32, 8, 8), np.uint8)); pal += [0] * 32; continue
            px.append(tiles3bpp(rom.at(5, 0x8C80 + 0x300 * r, 0x300)))
            for v in rom.at(5, 0xF280 + 16 * r, 16): pal += [v & 7, v >> 4 & 7]
        self.px, self.tpal = np.concatenate(px), np.array(pal)
        src = (7, 0xD984) if self.palette == 0x19 else (5, 0x8000 + 0x80 * self.palette)
        self.pal = bgr555(rom.at(src[0], src[1], 0x80)).reshape(8, 8, 3)

    def quad(self, m):
        """les 4 tuiles 8x8 d'un bloc 16x16 : (tuile, palette, miroir)"""
        f = int(self.flip[m])
        return [(int(t), (f >> 4 & 7) if f & 0x80 else int(self.tpal[t]), f >> k & 1) for k, t in enumerate(self.meta[m])]

    def render(self, rgb=None):
        im = np.zeros((self.h * 16, self.w * 16, 3), np.uint8)
        pal = (self.pal * 255 // 31).astype(np.uint8) if rgb is None else rgb
        blocks = {}
        for m in np.unique(self.cells & 127):
            b = np.zeros((16, 16, 3), np.uint8)
            for k, (t, p, h) in enumerate(self.quad(m)):
                q = self.px[t][:, ::-1] if h else self.px[t]
                b[(k >> 1) * 8:(k >> 1) * 8 + 8, (k & 1) * 8:(k & 1) * 8 + 8] = pal[p][q]
            blocks[m] = b
        for y in range(self.h):
            for x in range(self.w): im[y * 16:y * 16 + 16, x * 16:x * 16 + 16] = blocks[self.cells[y, x] & 127]
        return im


class Obj:
    def __init__(self, rom, r):
        self.flag, self.value = r[0], r[1]
        self.y, self.x = r[2] & 63, r[3] & 63
        self.facing, self.pal = r[3] >> 6, r[4] >> 5
        self.type, self.layer = r[5] >> 3 & 3, r[5] & 7
        self.solid, self.push = not r[5] & 0x20, bool(r[5] & 0x40); self.top = bool(r[5] & 0x80)
        self.sprite = r[6] & 127
        k = ((r[2] & 0xC0) >> 1 | r[4] & 31) * 2
        self.motion, self.attr = rom.at(0x0B, 0x87E4 + k, 2)
        self.motion, self.speed = self.motion & 63, self.motion >> 6      # allure de marche, dans les scènes comme en promenade


class Area:
    def __init__(self, rom, i):
        o = 0xB013 + rom.word(7, 0xAF3B + 2 * i)
        a = rom.at(7, o, 8)
        self.id, self.raw, self.map, self.sprites, self.name = i, a, a[1], a[2], a[7] & 63
        self.bg = ((a[6] & 0xE0) >> 3 | a[5] & 0xE0) >> 2
        o += 8
        self.objects = []
        while rom.at(7, o, 1)[0] != 0xFF:
            self.objects.append(Obj(rom, rom.at(7, o, 7))); o += 7
            if len(self.objects) > 64: raise ValueError('zone %02X : trop d\'objets' % i)
        p = 0xF9F8 + rom.word(5, 0xF920 + 2 * i)
        # 01:F38D : le jeu cherche à partir de la liste de la zone, et continue dans celles des zones suivantes
        self.first_exit = rom.word(5, 0xF920 + 2 * i) // 3
        self.exits = {}
        while True:
            x, y, t = rom.at(5, p, 3)
            if x == 0xFF: break
            self.exits.setdefault((x, y), t); p += 3


def exit_table(rom):
    out, p = [], 0xF9F8
    while rom.at(5, p, 1)[0] != 0xFF: out.append(tuple(rom.at(5, p, 3))); p += 3
    return out


def teleporters(rom):
    """{type: [(zone, x, y, direction, lieu)]} ; direction 0 haut, 1 droite, 2 bas, 3 gauche"""
    out = {}
    for t, addr, n, w in ((0, 0xF4A0, 217, 3), (1, 0xF79A, 86, 3), (2, 0xF72B, 37, 3), (6, 0xF89C, 33, 4)):
        rows = []
        for i in range(n):
            r = rom.at(5, addr + w * i, w)
            loc, r = (0, r) if w == 3 else (r[0], r[1:])
            rows.append((r[0], r[2] & 63, r[1], r[2] >> 6, loc))
        out[t] = rows
    return out


class Sprites:
    """Tuiles de sprites chargées pour une zone (01:A423, envoyées en VRAM à partir de la tuile 0x90) et images des objets (00:FDCA, 00:F13C)"""
    def __init__(self, rom, setno):
        self.rom = rom
        o = 0x88FC + rom.word(0x0B, 0x8892 + 2 * setno)
        head = rom.at(0x0B, o, 12)
        self.px = np.zeros((512, 8, 8), np.uint8)
        self.px[:16] = tiles3bpp(rom.at(4, 0xE520, 16 * 24))
        dest = [rom.word(1, 0xA5E0 + 2 * i) // 32 for i in range(45)]
        n = 0
        for i in range(6):
            for j in range(8 if i < 5 else 4):
                if not head[6 + i] >> (7 - j) & 1: continue
                g = rom.at(0x0B, o + 12 + n, 1)[0]; n += 1
                a, k = (0xD7A0 + (g & 127) * 0x60, 8) if g & 0x80 else (0x9A20 + g * 0x180, 16)
                d = dest[i * 8 + j]
                self.px[d:d + k] = tiles3bpp(rom.at(4, a, k * 24))
        a, k = (0xBE20, 128) if head[11] & 1 else (0xADA0, 96)
        self.px[240:240 + k] = tiles3bpp(rom.at(4, a, k * 24))
        self.pal = [bgr555(rom.at(7, 0xD824 + 16 * v, 16)) for v in head[:6]]
        self.pal += [bgr555(rom.at(7, 0xD834, 16)), bgr555(rom.at(7, 0xD824, 16))]

    @staticmethod
    def frame_at(rom, motion, facing, second=0):
        return 0xF13C + rom.word(0, 0xFDCA + 2 * motion) + (facing * 16 + 8 * second if motion < 5 else facing * 8)

    def frame(self, px, base, addr):
        """image 16x16 en indices 0-7"""
        im = np.zeros((16, 16), np.uint8)
        for k in range(4):
            t, a = self.rom.at(0, addr + 2 * k, 2)
            t = (base + t & 0x1FF) | (a & 1) << 8
            q = px[t % len(px)]
            if a & 0x40: q = q[:, ::-1]
            if a & 0x80: q = q[::-1]
            im[(k >> 1) * 8:(k >> 1) * 8 + 8, (k & 1) * 8:(k & 1) * 8 + 8] = q
        return im

    def object(self, o, facing=None, second=0):
        return self.frame(self.px, o.sprite * 4 - 0x90, self.frame_at(self.rom, o.motion, o.facing if facing is None else facing, second))

    def hero(self, facing, second=0):
        return self.frame(tiles3bpp(self.rom.at(4, 0x9A20, 0x180)), 0, self.frame_at(self.rom, 0, facing, second))


def area_actions(rom, i):
    """[(drapeau, valeur, action)] appliqués à l'arrivée dans une zone (06:BE77)"""
    k = rom.at(6, 0xBE77 + i, 1)[0]
    if k & 0x80: return []
    p, out = 0xBF15 + rom.word(6, 0xBEE3 + 2 * k), []
    while rom.at(6, p, 1)[0] != 0xFF: out.append(tuple(rom.at(6, p, 3))); p += 3
    return out


# ---------------------------------------------------------------- combats
N_ENEMIES = 0x51
# formes des monstres (02:D96C) : premier numéro, dernier + 1, début des masques, octets par masque, états, largeur, hauteur en tuiles
SHAPES = ((0, 0x18, 0, 5, 2, 6, 6), (0x18, 0x20, 0xF0, 8, 3, 8, 8), (0x20, 0x24, 0x1B0, 13, 4, 10, 10), (0x24, 0x26, 0x280, 35, 4, 28, 10))


class Monster:
    """Images d'un ennemi (09:8460, 02:D910, 0A:8000). etats[k][tuile] = image 8x8, None (vide) ou False (comme l'état précédent).
    Couleurs 0-7 : première palette, 8-15 : seconde."""
    def __init__(self, rom, i):
        r = rom.at(9, 0x8460 + 5 * i, 5)
        n = rom.at(2, 0xD8BF + i, 1)[0]
        a, _, base, size, states, self.w, self.h = next(c for c in SHAPES if c[0] <= n < c[1])
        off, src, k = 0x8000 + base + (n - a) * size * states, r[2] * 0x8000 + ((r[0] | r[1] << 8) & 0x7FFF), 0
        self.states = []
        for f in range(states):
            here, high = (np.unpackbits(np.frombuffer(rom.at(10, off + f * size + d, size), np.uint8)) for d in (0, 0x30C))
            st = []
            for t in range(self.w * self.h):
                if here[t]:
                    q = tiles3bpp(rom.b[src + 24 * k:src + 24 * k + 24])[0]; k += 1
                    st.append(q + (q > 0) * 8 * int(high[t]))
                else: st.append(None if high[t] else False)
            self.states.append(st)
        pals = [r[3], r[4]] if r[4] != 0xFF else [0x28, 0x29]
        self.pal = np.concatenate([bgr555(rom.at(9, 0x8000 + 16 * p, 16)) for p in pals])
