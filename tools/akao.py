"""Partitions du jeu : décodage image par image (4,5 ms), comme le pilote sonore d'origine.

Format « AKAO » de Square, troisième version. Sens des commandes d'après VGMTrans (licence zlib), vérifié en comparant
les notes, hauteurs et volumes obtenus à ceux du pilote d'origine.
"""
FRAME = 0.0045
LENGTHS = (0xC0, 0x90, 0x60, 0x40, 0x48, 0x30, 0x20, 0x24, 0x18, 0x10, 0x0C, 0x08, 0x06, 0x04, 0x03)
ARGS = dict(zip(range(0xD2, 0x100), (1, 2, 1, 2, 2, 3, 0, 3, 0, 2, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0,
                                     1, 0, 0, 1, 2, 1, 2, 2, 1, 3, 2, 2, 0, 0, 0, 0)))
s8 = lambda v: v - 256 if v > 127 else v


class Fade:
    """Valeur 0-255 qui peut glisser vers une autre."""
    def __init__(s, v): s.v = s.to = v; s.n = 0; s.d = 0
    def set(s, v): s.v = s.to = v; s.n = 0
    def slide(s, n, v):
        if not n: return s.set(v)
        s.to, s.n, s.d = v, n, (v - s.v) / n
    def tick(s):
        if s.n:
            s.n -= 1
            s.v = s.v + s.d if s.n else s.to


class Voice:
    def __init__(s, index, pc):
        s.i, s.pc, s.on = index, pc, True
        s.vol, s.pan = Fade(0), Fade(128)
        s.oct, s.trans, s.tune, s.inst, s.adsr = 4, 0, 0, 0, [None] * 4
        s.vib = s.trem = s.panlfo = None
        s.noise = s.echo = False
        s.wait, s.loops, s.slide, s.key, s.note, s.age = 0, [], None, None, None, 0
        s.bend = 1.0; s.bend_n = 0; s.bend_d = 0.0
        s.vib_t = 0                 # images depuis le début du vibrato

    def pitch(s):
        """Facteur de hauteur : glissement et vibrato (onde carrée qui s'installe en quatre périodes)."""
        k = s.bend
        if s.vib and s.vib_t:
            n = (s.vib_t - 1) // max(1, s.vib[1] + 1)
            d = ((s.vib[2] & 63) + 1) / 1120 * (1 if s.vib[0] == 0 else min(4, n // 2 + 1) / 4)
            up = n % 2 == 0
            m = s.vib[2] >> 6
            if m == 3: k *= 1 + d if up else 1 - d
            elif up: k *= 1 - d if m == 2 else 1 + d
        return k


class Player:
    """image() avance de 4,5 ms et rend les départs (kon) et les arrêts (koff) de notes."""
    def __init__(s, data, base, starts, end, tempo=0x78):
        s.d, s.base = data, base
        s.v = [Voice(i, a - base) for i, a in enumerate(starts) if a != end and a >= base]
        s.tempo, s.master, s.acc, s.t, s.nck = Fade(tempo), 255, 0, 0, 0
        s.jump = False

    def ptr(s, a): return (s.d[a] | s.d[a + 1] << 8) - s.base

    def step(s, v):
        """Lit les commandes jusqu'à la note suivante ; rend 'note', 'tie', 'rest' ou 'end'."""
        for _ in range(2000):
            if not 0 <= v.pc < len(s.d): v.on = False; return 'end'
            at = v.pc; c = s.d[at]; v.pc += 1
            if c < 0xD2:
                v.wait = LENGTHS[c % 15]; k = c // 15; v.at = at
                if k == 12: return 'tie'
                if k == 13: return 'rest'
                v.note = v.oct * 12 + k
                return 'note'
            n = ARGS[c]; p = s.d[v.pc:v.pc + n]; v.pc += n
            if len(p) < n: v.on = False; return 'end'
            if c == 0xD2: v.vol.set(p[0])
            elif c == 0xD3: v.vol.slide(p[0], p[1])
            elif c == 0xD4: v.pan.set(p[0])
            elif c == 0xD5: v.pan.slide(p[0], p[1])
            elif c == 0xD6: v.slide = (p[0] + 1, s8(p[1]))
            elif c == 0xD7: v.vib = tuple(p)
            elif c == 0xD8: v.vib = None
            elif c == 0xD9: v.trem = tuple(p)
            elif c == 0xDA: v.trem = None
            elif c == 0xDB: v.panlfo = tuple(p)
            elif c == 0xDC: v.panlfo = None
            elif c == 0xDD: s.nck = p[0] & 31
            elif c == 0xDE: v.noise = True
            elif c == 0xDF: v.noise = False
            elif c == 0xE2: v.echo = True
            elif c == 0xE3: v.echo = False
            elif c == 0xE4: v.oct = p[0]
            elif c == 0xE5: v.oct += 1
            elif c == 0xE6: v.oct -= 1
            elif c == 0xE7: v.trans = s8(p[0])
            elif c == 0xE8: v.trans += s8(p[0])
            elif c == 0xE9: v.tune = p[0]
            elif c == 0xEA: v.inst = p[0]; v.adsr = [None] * 4
            elif 0xEB <= c <= 0xEE: v.adsr[c - 0xEB] = p[0]
            elif c == 0xEF: v.adsr = [None] * 4
            elif c == 0xF0: v.loops.append([v.pc, p[0] + 1 if p[0] else 0, 0])
            elif c == 0xF1:
                if v.loops:
                    l = v.loops[-1]
                    if l[1] == 0: v.forever = True; v.pc = l[0]
                    elif l[1] == 1: v.loops.pop()
                    else: l[1] -= 1; v.pc = l[0]
            elif c == 0xF3: s.tempo.set(p[0])
            elif c == 0xF4: s.tempo.slide(p[0], p[1])
            elif c == 0xF8: s.master = p[0]
            elif c == 0xF9:                                 # sortie de boucle au n-ième passage
                if v.loops:
                    v.loops[-1][2] += 1
                    if v.loops[-1][2] == p[0]:
                        if v.loops[-1][1] == 1: v.loops.pop()
                        v.pc = (p[1] | p[2] << 8) - s.base
            elif c == 0xFA: v.pc = (p[0] | p[1] << 8) - s.base
            elif c == 0xFB:
                if s.jump: v.pc = (p[0] | p[1] << 8) - s.base
            elif c in (0xF2, 0xFC, 0xFD, 0xFE, 0xFF): v.on = False; return 'end'
        v.on = False
        return 'end'

    def state(s):
        """Repère de l'endroit de la partition, pour trouver la boucle du morceau."""
        return tuple((v.on, v.pc, v.wait, v.inst, v.oct, v.trans, int(v.vol.v), tuple(l[0] for l in v.loops), tuple(l[1] for l in v.loops)) for v in s.v)

    def frame(s):
        """Rend [(voix, 'on' ou 'off')] pour cette image, et indique si la partition a avancé (s.ticked)."""
        out = []
        s.t += 1
        s.acc += s.tempo.v
        s.ticked = s.acc >= 256
        for v in s.v:
            if v.vib_t: v.vib_t += 1
        if not s.ticked: return out
        s.acc -= 256
        s.tempo.tick()
        for v in s.v:
            if not v.on: continue
            v.vol.tick(); v.pan.tick(); v.age += 1
            if v.bend_n: v.bend += v.bend_d; v.bend_n -= 1
            if v.vib and not v.vib_t and v.age >= v.vib[0]: v.vib_t = 1
            v.wait -= 1
            if v.wait <= 0:
                k = s.step(v)
                if k == 'note':
                    v.key = v.note + v.trans; v.age = 0; v.bend = 1.0; v.bend_n = 0; v.vib_t = 1 if v.vib and not v.vib[0] else 0; out.append((v, 'on'))
                elif k == 'end' or k == 'rest': out.append((v, 'off'))
                if v.slide and k in ('note', 'tie'): v.bend_n, v.bend_d = v.slide[0], (v.bend * 2 ** (v.slide[1] / 12) - v.bend) / v.slide[0]; v.slide = None
            elif v.wait == 2 and v.on and (s.d[v.pc] if v.pc < len(s.d) else 0xFF) not in range(180, 195):
                if not s.tied(v): out.append((v, 'off'))
        return out

    def tied(s, v):
        """La prochaine note prolonge-t-elle celle-ci ? (en suivant les commandes)"""
        import copy
        w = copy.copy(v); w.loops = [l[:] for l in v.loops]; w.vol = copy.copy(v.vol); w.pan = copy.copy(v.pan); w.adsr = v.adsr[:]
        keep = s.tempo, s.master, s.nck; s.tempo = copy.copy(s.tempo)
        k = s.step(w); s.tempo, s.master, s.nck = keep
        return k == 'tie'


def tuning(t): return 1 + t / 256 if t < 128 else t / 256
