"""Petit processeur 65816, juste assez pour exécuter des scènes de la ROM du joueur (l'écran titre) sur son ordinateur.
La mémoire vidéo, les palettes, les transferts et les registres d'affichage sont suivis ; le son ne l'est pas."""
import numpy as np

A = {}      # code : (nom, mode, octets)
def _t(names, mode, codes): A.update({c: (n, mode) for n, c in zip(names.split(), codes)})
G8 = 'ORA AND EOR ADC STA LDA CMP SBC'
for m, lo in (('dpxi', 1), ('sr', 3), ('dp', 5), ('dpil', 7), ('imm', 9), ('abs', 13), ('long', 15), ('dpiy', 17), ('dpi', 18), ('sriy', 19),
              ('dpx', 21), ('dpily', 23), ('absy', 25), ('absx', 29), ('longx', 31)):
    _t(G8, m, [lo + 32 * k for k in range(8)])
del A[0x89]
A.update({c: (n, m) for c, n, m in (
    (0x89, 'BIT', 'imm'), (0x24, 'BIT', 'dp'), (0x2C, 'BIT', 'abs'), (0x34, 'BIT', 'dpx'), (0x3C, 'BIT', 'absx'),
    (0x06, 'ASL', 'dp'), (0x0E, 'ASL', 'abs'), (0x16, 'ASL', 'dpx'), (0x1E, 'ASL', 'absx'), (0x0A, 'ASL', 'acc'),
    (0x26, 'ROL', 'dp'), (0x2E, 'ROL', 'abs'), (0x36, 'ROL', 'dpx'), (0x3E, 'ROL', 'absx'), (0x2A, 'ROL', 'acc'),
    (0x46, 'LSR', 'dp'), (0x4E, 'LSR', 'abs'), (0x56, 'LSR', 'dpx'), (0x5E, 'LSR', 'absx'), (0x4A, 'LSR', 'acc'),
    (0x66, 'ROR', 'dp'), (0x6E, 'ROR', 'abs'), (0x76, 'ROR', 'dpx'), (0x7E, 'ROR', 'absx'), (0x6A, 'ROR', 'acc'),
    (0xC6, 'DEC', 'dp'), (0xCE, 'DEC', 'abs'), (0xD6, 'DEC', 'dpx'), (0xDE, 'DEC', 'absx'), (0x3A, 'DEC', 'acc'),
    (0xE6, 'INC', 'dp'), (0xEE, 'INC', 'abs'), (0xF6, 'INC', 'dpx'), (0xFE, 'INC', 'absx'), (0x1A, 'INC', 'acc'),
    (0x04, 'TSB', 'dp'), (0x0C, 'TSB', 'abs'), (0x14, 'TRB', 'dp'), (0x1C, 'TRB', 'abs'),
    (0x64, 'STZ', 'dp'), (0x74, 'STZ', 'dpx'), (0x9C, 'STZ', 'abs'), (0x9E, 'STZ', 'absx'),
    (0xA2, 'LDX', 'immx'), (0xA6, 'LDX', 'dp'), (0xAE, 'LDX', 'abs'), (0xB6, 'LDX', 'dpy'), (0xBE, 'LDX', 'absy'),
    (0xA0, 'LDY', 'immx'), (0xA4, 'LDY', 'dp'), (0xAC, 'LDY', 'abs'), (0xB4, 'LDY', 'dpx'), (0xBC, 'LDY', 'absx'),
    (0x86, 'STX', 'dp'), (0x8E, 'STX', 'abs'), (0x96, 'STX', 'dpy'), (0x84, 'STY', 'dp'), (0x8C, 'STY', 'abs'), (0x94, 'STY', 'dpx'),
    (0xE0, 'CPX', 'immx'), (0xE4, 'CPX', 'dp'), (0xEC, 'CPX', 'abs'), (0xC0, 'CPY', 'immx'), (0xC4, 'CPY', 'dp'), (0xCC, 'CPY', 'abs'))})
BRANCH = {0x10: (0x80, 0), 0x30: (0x80, 1), 0x50: (0x40, 0), 0x70: (0x40, 1), 0x90: (1, 0), 0xB0: (1, 1), 0xD0: (2, 0), 0xF0: (2, 1)}


class Cpu:
    N, V, M, X, D, I, Z, C = 0x80, 0x40, 0x20, 0x10, 8, 4, 2, 1

    def __init__(s, rom):
        s.rom = rom; s.ram = bytearray(0x20000); s.vram = bytearray(0x10000); s.cg = bytearray(512); s.oam = bytearray(544)
        s.io = bytearray(0x8000); s.a = s.x = s.y = s.d = 0; s.s = 0x1FFF; s.db = s.pb = s.pc = 0; s.p = 0x34
        s.latch = {}; s.m7 = [0] * 6; s.m7b = 0; s.cga = s.oama = s.va = s.wa = 0; s.hooks = {}

    # ---- mémoire
    def rd(s, a):
        a &= 0xFFFFFF; b, o = a >> 16, a & 0xFFFF
        if b in (0x7E, 0x7F): return s.ram[a & 0x1FFFF]
        if o >= 0x8000: return s.rom[((b & 0x7F) << 15 | o & 0x7FFF) % len(s.rom)]
        if o < 0x2000: return s.ram[o]
        return s.io[o]
    def wr(s, a, v):
        a &= 0xFFFFFF; b, o = a >> 16, a & 0xFFFF
        if b in (0x7E, 0x7F): s.ram[a & 0x1FFFF] = v
        elif o < 0x2000: s.ram[o] = v
        elif o < 0x8000 and b < 0x40: s.reg(o, v)
    def reg(s, o, v):
        io = s.io; io[o] = v
        if 0x210D <= o <= 0x2114: s.latch[o] = (s.latch.get(o, 0) >> 8 | v << 8) & 0xFFFF
        elif o == 0x2116: s.va = s.va & 0xFF00 | v
        elif o == 0x2117: s.va = s.va & 0xFF | v << 8
        elif o in (0x2118, 0x2119):
            s.vram[(s.va << 1 | o & 1) & 0xFFFF] = v
            if (io[0x2115] >> 7) == (o & 1): s.va = s.va + (1, 32, 128, 128)[io[0x2115] & 3] & 0xFFFF
        elif 0x211B <= o <= 0x2120: s.m7[o - 0x211B] = v << 8 | s.m7b; s.m7b = v
        elif o == 0x2121: s.cga = v * 2
        elif o == 0x2122: s.cg[s.cga & 511] = v; s.cga += 1
        elif o in (0x2102, 0x2103): s.oama = (io[0x2102] | (io[0x2103] & 1) << 8) * 2
        elif o == 0x2104:
            if s.oama < 544: s.oam[s.oama] = v
            s.oama += 1
        elif o == 0x2132:
            for k in range(3):
                if v & 0x20 << k: s.latch['c%d' % k] = v & 31
        elif 0x2181 <= o <= 0x2183: k = 8 * (o - 0x2181); s.wa = (s.wa & ~(255 << k) | v << k) & 0x1FFFF
        elif o == 0x2180: s.ram[s.wa] = v; s.wa = s.wa + 1 & 0x1FFFF
        elif o == 0x4203: r = io[0x4202] * v; io[0x4216] = r & 255; io[0x4217] = r >> 8
        elif o == 0x4206:
            n = io[0x4204] | io[0x4205] << 8; q, r = (n // v, n % v) if v else (0xFFFF, n)
            io[0x4214], io[0x4215], io[0x4216], io[0x4217] = q & 255, q >> 8, r & 255, r >> 8
        elif o == 0x420B:
            for c in range(8):
                if v >> c & 1: s.dma(0x4300 + 16 * c)
    def dma(s, b):
        io = s.io; mode = io[b]; a = io[b + 2] | io[b + 3] << 8; bank = io[b + 4] << 16; n = io[b + 5] | io[b + 6] << 8 or 0x10000
        pat = ((0,), (0, 1), (0, 0), (0, 0, 1, 1), (0, 1, 2, 3))[min(mode & 7, 4)]; step = 0 if mode & 8 else -1 if mode & 16 else 1
        for i in range(n):
            s.reg(0x2100 + io[b + 1] + pat[i % len(pat)], s.rd(bank | a)); a = a + step & 0xFFFF
        io[b + 2], io[b + 3], io[b + 5], io[b + 6] = a & 255, a >> 8, 0, 0
    def rw(s, a, w): return s.rd(a) | (s.rd(a + 1) << 8 if w else 0)
    def ww(s, a, v, w):
        s.wr(a, v & 255)
        if w: s.wr(a + 1, v >> 8 & 255)
    def push(s, v): s.ram[s.s] = v & 255; s.s = s.s - 1 & 0xFFFF
    def pull(s): s.s = s.s + 1 & 0xFFFF; return s.ram[s.s]
    def push2(s, v): s.push(v >> 8); s.push(v)
    def pull2(s): v = s.pull(); return v | s.pull() << 8
    def f1(s): v = s.rd(s.pb << 16 | s.pc); s.pc = s.pc + 1 & 0xFFFF; return v
    def f2(s): v = s.f1(); return v | s.f1() << 8
    def f3(s): v = s.f2(); return v | s.f1() << 16

    def ea(s, m):
        B = s.db << 16
        if m == 'dp': return s.d + s.f1() & 0xFFFF
        if m == 'dpx': return s.d + s.f1() + s.x & 0xFFFF
        if m == 'dpy': return s.d + s.f1() + s.y & 0xFFFF
        if m == 'abs': return B | s.f2()
        if m == 'absx': return (B | s.f2()) + s.x
        if m == 'absy': return (B | s.f2()) + s.y
        if m == 'long': return s.f3()
        if m == 'longx': return s.f3() + s.x
        if m == 'dpi': return B | s.rw(s.d + s.f1(), 1)
        if m == 'dpiy': return (B | s.rw(s.d + s.f1(), 1)) + s.y
        if m == 'dpxi': return B | s.rw(s.d + s.f1() + s.x & 0xFFFF, 1)
        if m in ('dpil', 'dpily'):
            q = s.d + s.f1(); return (s.rw(q, 1) | s.rd(q + 2) << 16) + (s.y if m == 'dpily' else 0)
        if m == 'sr': return s.s + s.f1() & 0xFFFF
        if m == 'sriy': return (B | s.rw(s.s + s.f1() & 0xFFFF, 1)) + s.y
        raise ValueError(m)
    def nz(s, v, w): s.p = s.p & 0x7D | (0 if v & (0xFFFF if w else 0xFF) else 2) | (v >> (15 if w else 7) & 1) << 7
    def setp(s, v):
        s.p = v
        if v & 16: s.x &= 255; s.y &= 255
    def seta(s, v, w): s.a = v & 0xFFFF if w else s.a & 0xFF00 | v & 255

    def call(s, pc, limit=50_000_000):
        """JSL pc, jusqu'à son retour."""
        s.push(0xFF); s.push2(0xFFFE)
        s.pb, s.pc = pc >> 16, pc & 0xFFFF
        for _ in range(limit):
            if s.pc == 0xFFFF and s.pb == 0xFF: return
            h = s.hooks.get(s.pb << 16 | s.pc)
            if h: h(); s.pc = s.pull2() + 1 & 0xFFFF; s.pb = s.pull(); continue
            s.step()
        raise RuntimeError('la scène ne se termine pas')

    def step(s):
        here = s.pb << 16 | s.pc; c = s.f1(); w = not s.p & 32; wx = not s.p & 16
        if c in BRANCH:
            r = s.f1(); f, on = BRANCH[c]
            if bool(s.p & f) == bool(on): s.pc = s.pc + (r ^ 128) - 128 & 0xFFFF
            return
        if c in A:
            n, m = A[c]
            if n in ('LDX', 'LDY', 'STX', 'STY', 'CPX', 'CPY'): w = wx
            mk, top = (0xFFFF, 0x8000) if w else (0xFF, 0x80)
            if n in ('ASL', 'ROL', 'LSR', 'ROR', 'DEC', 'INC'):
                e = None if m == 'acc' else s.ea(m); v = s.a & mk if e is None else s.rw(e, w)
                if n == 'ASL': cy, v = v & top, v << 1
                elif n == 'ROL': cy, v = v & top, v << 1 | s.p & 1
                elif n == 'LSR': cy, v = v & 1, v >> 1
                elif n == 'ROR': cy, v = v & 1, v >> 1 | (top if s.p & 1 else 0)
                else: cy = None; v += 1 if n == 'INC' else -1
                v &= mk
                if cy is not None: s.p = s.p & 0xFE | bool(cy)
                s.nz(v, w)
                if e is None: s.seta(v, w)
                else: s.ww(e, v, w)
                return
            if n in ('STA', 'STX', 'STY', 'STZ'):
                s.ww(s.ea(m), {'STA': s.a, 'STX': s.x, 'STY': s.y, 'STZ': 0}[n], w); return
            if n in ('TSB', 'TRB'):
                e = s.ea(m); v = s.rw(e, w); s.p = s.p & 0xFD | (0 if v & s.a & mk else 2)
                s.ww(e, v | s.a if n == 'TSB' else v & ~s.a, w); return
            v = (s.f2() if w else s.f1()) if m in ('imm', 'immx') else s.rw(s.ea(m), w)
            if n == 'LDA': s.seta(v, w)
            elif n == 'LDX': s.x = v
            elif n == 'LDY': s.y = v
            elif n == 'ORA': v = (s.a | v) & mk; s.seta(v, w)
            elif n == 'AND': v &= s.a; s.seta(v, w)
            elif n == 'EOR': v = (s.a ^ v) & mk; s.seta(v, w)
            elif n == 'BIT':
                s.p = s.p & 0xFD | (0 if v & s.a & mk else 2)
                if m != 'imm': s.p = s.p & 0x3F | (0x80 if v & top else 0) | (0x40 if v & top >> 1 else 0)
                return
            elif n in ('CMP', 'CPX', 'CPY'):
                r = {'CMP': s.a, 'CPX': s.x, 'CPY': s.y}[n] & mk; s.p = s.p & 0xFE | (r >= v); s.nz(r - v & mk, w); return
            else:
                r = s.a & mk
                if s.p & 8:                                     # décimal
                    k, cy, o = (4 if w else 2), s.p & 1, 0; sub = n == 'SBC'
                    for i in range(k):
                        x, y = r >> 4 * i & 15, v >> 4 * i & 15
                        t = x - y - (1 - cy) if sub else x + y + cy
                        cy = (t >= 0) if sub else (t > 9); o |= t % 10 << 4 * i
                    s.p = s.p & 0xFE | bool(cy); s.seta(o, w); s.nz(o, w); return
                if n == 'SBC': v ^= mk
                t = r + v + (s.p & 1); s.p = s.p & 0xBE | (t > mk) | (0x40 if ~(r ^ v) & (r ^ t) & top else 0); v = t & mk; s.seta(v, w)
            s.nz(v, w); return
        a = s.a
        if c == 0x20: v = s.f2(); s.push2(s.pc - 1 & 0xFFFF); s.pc = v
        elif c == 0x22: v = s.f3(); s.push(s.pb); s.push2(s.pc - 1 & 0xFFFF); s.pb, s.pc = v >> 16, v & 0xFFFF
        elif c == 0x60: s.pc = s.pull2() + 1 & 0xFFFF
        elif c == 0x6B: s.pc = s.pull2() + 1 & 0xFFFF; s.pb = s.pull()
        elif c == 0x4C: s.pc = s.f2()
        elif c == 0x5C: v = s.f3(); s.pb, s.pc = v >> 16, v & 0xFFFF
        elif c == 0x6C: s.pc = s.rw(s.f2(), 1)
        elif c == 0x7C: s.pc = s.rw(s.pb << 16 | s.f2() + s.x & 0xFFFF, 1)
        elif c == 0xFC: v = s.f2(); s.push2(s.pc - 1 & 0xFFFF); s.pc = s.rw(s.pb << 16 | v + s.x & 0xFFFF, 1)
        elif c == 0xDC: q = s.f2(); s.pc = s.rw(q, 1); s.pb = s.rd(q + 2)
        elif c == 0x80: r = s.f1(); s.pc = s.pc + (r ^ 128) - 128 & 0xFFFF
        elif c == 0x82: r = s.f2(); s.pc = s.pc + r & 0xFFFF
        elif c == 0xC2: s.setp(s.p & ~s.f1())
        elif c == 0xE2: s.setp(s.p | s.f1())
        elif c == 0x18: s.p &= 0xFE
        elif c == 0x38: s.p |= 1
        elif c == 0x58: s.p &= 0xFB
        elif c == 0x78: s.p |= 4
        elif c == 0xB8: s.p &= 0xBF
        elif c == 0xD8: s.p &= 0xF7
        elif c == 0xF8: s.p |= 8
        elif c == 0xEA: pass
        elif c == 0xEB: s.a = (a >> 8 | a << 8) & 0xFFFF; s.nz(s.a & 255, 0)
        elif c in (0xAA, 0xA8, 0xBA, 0xBB, 0x9B): 
            v = {0xAA: a, 0xA8: a, 0xBA: s.s, 0xBB: s.y, 0x9B: s.x}[c] & (0xFFFF if wx else 255); s.nz(v, wx)
            if c in (0xAA, 0xBA, 0xBB): s.x = v
            else: s.y = v
        elif c in (0x8A, 0x98): v = s.x if c == 0x8A else s.y; s.seta(v, w); s.nz(v, w)
        elif c == 0x9A: s.s = s.x
        elif c == 0x5B: s.d = a; s.nz(a, 1)
        elif c == 0x7B: s.a = s.d; s.nz(s.a, 1)
        elif c == 0x1B: s.s = a
        elif c == 0x3B: s.a = s.s; s.nz(s.a, 1)
        elif c in (0xE8, 0xCA): s.x = s.x + (1 if c == 0xE8 else -1) & (0xFFFF if wx else 255); s.nz(s.x, wx)
        elif c in (0xC8, 0x88): s.y = s.y + (1 if c == 0xC8 else -1) & (0xFFFF if wx else 255); s.nz(s.y, wx)
        elif c == 0x48: s.push2(a) if w else s.push(a)
        elif c == 0xDA: s.push2(s.x) if wx else s.push(s.x)
        elif c == 0x5A: s.push2(s.y) if wx else s.push(s.y)
        elif c == 0x68: v = s.pull2() if w else s.pull(); s.seta(v, w); s.nz(v, w)
        elif c == 0xFA: s.x = s.pull2() if wx else s.pull(); s.nz(s.x, wx)
        elif c == 0x7A: s.y = s.pull2() if wx else s.pull(); s.nz(s.y, wx)
        elif c == 0x08: s.push(s.p)
        elif c == 0x28: s.setp(s.pull())
        elif c == 0x0B: s.push2(s.d)
        elif c == 0x2B: s.d = s.pull2(); s.nz(s.d, 1)
        elif c == 0x8B: s.push(s.db)
        elif c == 0xAB: s.db = s.pull(); s.nz(s.db, 0)
        elif c == 0x4B: s.push(s.pb)
        elif c == 0xF4: s.push2(s.f2())
        elif c == 0xD4: s.push2(s.rw(s.d + s.f1(), 1))
        elif c == 0x62: r = s.f2(); s.push2(s.pc + r & 0xFFFF)
        elif c in (0x54, 0x44):
            db = s.f1(); sb = s.f1(); k = 1 if c == 0x54 else -1; mk = 0xFFFF if wx else 255; s.db = db
            for _ in range(s.a + 1):
                s.wr(db << 16 | s.y, s.rd(sb << 16 | s.x)); s.x = s.x + k & mk; s.y = s.y + k & mk
            s.a = 0xFFFF
        else: raise RuntimeError('instruction %02X en %06X' % (c, here))
