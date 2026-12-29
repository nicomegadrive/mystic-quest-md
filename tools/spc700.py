"""Petit émulateur du processeur sonore SPC700 : fait tourner le pilote lu dans la ROM et note ce qu'il écrit à la puce.

Seul le temporisateur 0 est vraiment géré, et l'attente du pilote est sautée : une seconde de bruitage demande moins d'une seconde.
"""


class Spc:
    TICK = 0x24 * 128                                   # 4,5 ms en cycles
    def __init__(s, ram, pc):
        s.m = bytearray(ram); s.pc, s.a, s.x, s.y, s.sp = pc, 0, 0, 0, 0xEF
        s.n = s.z = s.c = s.v = s.h = s.p = 0
        s.t = 0; s.next = s.TICK; s.cnt = 0; s.inp = [0] * 4; s.out = [0] * 4; s.reg = bytearray(128); s.ra = 0; s.log = []

    # ---- mémoire
    def rd(s, a):
        a &= 0xFFFF
        if 0xF0 <= a < 0x100:
            if a == 0xFD:
                if s.t < s.next and not s.cnt: s.t = s.next      # rien à faire avant le prochain battement
                while s.t >= s.next: s.next += s.TICK; s.cnt += 1
                v = s.cnt & 15; s.cnt = 0; return v
            if 0xF4 <= a <= 0xF7: return s.inp[a - 0xF4]
            if a == 0xF3: return s.reg[s.ra & 127]
            if a == 0xFE: s.t += 128 * 128; return 1              # attente du démarrage
            if a == 0xFF: return 0
        return s.m[a]
    def wr(s, a, v):
        a &= 0xFFFF
        if 0xF0 <= a < 0x100:
            if a == 0xF2: s.ra = v
            elif a == 0xF3:
                if s.ra < 128: s.log.append((s.t, s.ra, v)); s.reg[s.ra] = v
            elif 0xF4 <= a <= 0xF7: s.out[a - 0xF4] = v
            elif a == 0xF1:
                if v & 0x10: s.inp[0] = s.inp[1] = 0
                if v & 0x20: s.inp[2] = s.inp[3] = 0
            return
        s.m[a] = v
    def im(s): v = s.m[s.pc]; s.pc = s.pc + 1 & 0xFFFF; return v
    def im2(s): v = s.m[s.pc] | s.m[s.pc + 1 & 0xFFFF] << 8; s.pc = s.pc + 2 & 0xFFFF; return v
    def dp(s, o=0): return s.p << 8 | (s.im() + o & 255)
    def rw(s, a): return s.rd(a) | s.rd((a & 0xFF00) | (a + 1 & 255)) << 8
    def ww(s, a, v): s.wr(a, v & 255); s.wr((a & 0xFF00) | (a + 1 & 255), v >> 8 & 255)
    def push(s, v): s.m[0x100 | s.sp] = v; s.sp = s.sp - 1 & 255
    def pop(s): s.sp = s.sp + 1 & 255; return s.m[0x100 | s.sp]
    def nz(s, v): s.n = v >> 7 & 1; s.z = v == 0; return v
    def psw(s): return s.n << 7 | s.v << 6 | s.p << 5 | s.h << 3 | int(s.z) << 1 | s.c
    def setpsw(s, v): s.n, s.v, s.p, s.h, s.z, s.c = v >> 7 & 1, v >> 6 & 1, v >> 5 & 1, v >> 3 & 1, v >> 1 & 1, v & 1
    def br(s, ok):
        d = s.im()
        if ok: s.pc = s.pc + (d - 256 if d > 127 else d) & 0xFFFF; s.t += 2

    # ---- calculs
    def cmp(s, a, b): r = a - b; s.c = int(r >= 0); s.nz(r & 255)
    def adc(s, a, b):
        r = a + b + s.c; s.v = int(~(a ^ b) & (a ^ r) & 0x80 > 0); s.h = int((a & 15) + (b & 15) + s.c > 15); s.c = int(r > 255); return s.nz(r & 255)
    def alu(s, op, a, b):
        if op == 0: return s.nz(a | b)
        if op == 1: return s.nz(a & b)
        if op == 2: return s.nz(a ^ b)
        if op == 3: s.cmp(a, b); return None
        return s.adc(a, b if op == 4 else b ^ 255)
    def shift(s, op, v):
        if op == 0: s.c = v >> 7; v = v << 1 & 255
        elif op == 1: k = s.c; s.c = v >> 7; v = v << 1 & 255 | k
        elif op == 2: s.c = v & 1; v >>= 1
        elif op == 3: k = s.c; s.c = v & 1; v = v >> 1 | k << 7
        elif op == 4: v = v - 1 & 255
        else: v = v + 1 & 255
        return s.nz(v)

    def ea(s, lo):
        """Adresse des modes communs (5 bits faibles du code)."""
        if lo == 0x04: return s.dp()
        if lo == 0x05: return s.im2()
        if lo == 0x06: return s.p << 8 | s.x
        if lo == 0x07: return s.rw(s.dp(s.x))
        if lo == 0x14: return s.dp(s.x)
        if lo == 0x15: return s.im2() + s.x
        if lo == 0x16: return s.im2() + s.y
        return s.rw(s.dp()) + s.y                       # 17

    def step(s):
        o = s.im(); s.t += 4; lo, hi = o & 31, o >> 5
        if lo in (0x04, 0x05, 0x06, 0x07, 0x14, 0x15, 0x16, 0x17):
            a = s.ea(lo)
            if hi == 6: s.wr(a, s.a)
            elif hi == 7: s.a = s.nz(s.rd(a))
            else:
                r = s.alu(hi, s.a, s.rd(a))
                if r is not None: s.a = r
        elif lo == 0x08 and hi != 6:
            if hi == 7: s.a = s.nz(s.im())
            else:
                r = s.alu(hi, s.a, s.im())
                if r is not None: s.a = r
        elif lo in (0x09, 0x18, 0x19) and hi < 6:
            if lo == 0x19: b, a = s.rd(s.p << 8 | s.y), s.p << 8 | s.x
            else: b = s.rd(s.dp()) if lo == 9 else s.im(); a = s.dp()
            r = s.alu(hi, s.rd(a), b)
            if r is not None: s.wr(a, r)
        elif lo == 0x02 or lo == 0x12:
            a = s.dp(); v = s.rd(a); s.wr(a, v | 1 << hi if lo == 2 else v & ~(1 << hi))
        elif lo == 0x03 or lo == 0x13: v = s.rd(s.dp()) >> hi & 1; s.br(v == (lo == 3))
        elif lo == 0x10: s.br((not s.n, s.n, not s.v, s.v, not s.c, s.c, not s.z, s.z)[hi])
        elif lo == 0x01 or lo == 0x11: s.call(s.m[0xFFDE - 2 * (o >> 4)] | s.m[0xFFDF - 2 * (o >> 4)] << 8)
        elif lo in (0x0B, 0x0C, 0x1B) and hi < 6:
            a = s.im2() if lo == 0x0C else s.dp(s.x if lo == 0x1B else 0); s.wr(a, s.shift(hi, s.rd(a)))
        elif lo == 0x1C and hi < 6: s.a = s.shift(hi, s.a)
        else: s.other(o)

    def call(s, a): s.push(s.pc >> 8); s.push(s.pc & 255); s.pc = a
    def bit1(s): v = s.im2(); return s.rd(v & 0x1FFF) >> (v >> 13) & 1, v

    def other(s, o):
        if o == 0x00: pass
        elif o == 0x8D: s.y = s.nz(s.im())
        elif o == 0xCD: s.x = s.nz(s.im())
        elif o == 0x8F: v = s.im(); s.wr(s.dp(), v)
        elif o == 0xFA: v = s.rd(s.dp()); s.wr(s.dp(), v)
        elif o == 0xE9: s.x = s.nz(s.rd(s.im2()))
        elif o == 0xEC: s.y = s.nz(s.rd(s.im2()))
        elif o == 0xEB: s.y = s.nz(s.rd(s.dp()))
        elif o == 0xFB: s.y = s.nz(s.rd(s.dp(s.x)))
        elif o == 0xF8: s.x = s.nz(s.rd(s.dp()))
        elif o == 0xF9: s.x = s.nz(s.rd(s.dp(s.y)))
        elif o == 0xC9: s.wr(s.im2(), s.x)
        elif o == 0xCC: s.wr(s.im2(), s.y)
        elif o == 0xCB: s.wr(s.dp(), s.y)
        elif o == 0xDB: s.wr(s.dp(s.x), s.y)
        elif o == 0xD8: s.wr(s.dp(), s.x)
        elif o == 0xD9: s.wr(s.dp(s.y), s.x)
        elif o == 0x5D: s.x = s.nz(s.a)
        elif o == 0x7D: s.a = s.nz(s.x)
        elif o == 0xDD: s.a = s.nz(s.y)
        elif o == 0xFD: s.y = s.nz(s.a)
        elif o == 0x9D: s.x = s.nz(s.sp)
        elif o == 0xBD: s.sp = s.x
        elif o == 0xAF: s.wr(s.p << 8 | s.x, s.a); s.x = s.x + 1 & 255
        elif o == 0xBF: s.a = s.nz(s.rd(s.p << 8 | s.x)); s.x = s.x + 1 & 255
        elif o == 0xC8: s.cmp(s.x, s.im())
        elif o == 0xAD: s.cmp(s.y, s.im())
        elif o == 0x1E: s.cmp(s.x, s.rd(s.im2()))
        elif o == 0x3E: s.cmp(s.x, s.rd(s.dp()))
        elif o == 0x5E: s.cmp(s.y, s.rd(s.im2()))
        elif o == 0x7E: s.cmp(s.y, s.rd(s.dp()))
        elif o == 0x1D: s.x = s.nz(s.x - 1 & 255)
        elif o == 0x3D: s.x = s.nz(s.x + 1 & 255)
        elif o == 0xDC: s.y = s.nz(s.y - 1 & 255)
        elif o == 0xFC: s.y = s.nz(s.y + 1 & 255)
        elif o in (0x1A, 0x3A):
            a = s.dp(); v = s.rw(a) + (1 if o == 0x3A else -1) & 0xFFFF; s.ww(a, v); s.n = v >> 15; s.z = v == 0
        elif o == 0x5A: v = (s.y << 8 | s.a) - s.rw(s.dp()); s.c = int(v >= 0); s.n = v >> 15 & 1; s.z = v & 0xFFFF == 0
        elif o in (0x7A, 0x9A):
            b = s.rw(s.dp()); s.c = int(o == 0x9A)
            if o == 0x9A: b ^= 0xFFFF
            s.a = s.adc(s.a, b & 255); s.y = s.adc(s.y, b >> 8); s.z = not (s.a or s.y)
        elif o == 0xBA: v = s.rw(s.dp()); s.a, s.y = v & 255, v >> 8; s.n = v >> 15; s.z = v == 0
        elif o == 0xDA: s.ww(s.dp(), s.y << 8 | s.a)
        elif o == 0xCF: v = s.y * s.a; s.a, s.y = v & 255, v >> 8; s.nz(s.y); s.t += 5
        elif o == 0x9E:
            v = s.y << 8 | s.a; x = s.x; s.v = int(s.y >= x); s.h = int((s.y & 15) >= (x & 15)); s.t += 8
            if s.y < x * 2: s.a, s.y = v // x & 255, v % x
            else: s.a, s.y = 255 - (v - (x << 9)) // (256 - x) & 255, x + (v - (x << 9)) % (256 - x) & 255
            s.nz(s.a)
        elif o == 0x9F: s.a = s.nz(s.a >> 4 | s.a << 4 & 255)
        elif o == 0x2F: s.br(True)
        elif o == 0x3F: s.call(s.im2())
        elif o == 0x4F: s.call(0xFF00 | s.im())
        elif o == 0x5F: s.pc = s.im2()
        elif o == 0x1F: a = s.im2() + s.x & 0xFFFF; s.pc = s.rd(a) | s.rd(a + 1) << 8
        elif o == 0x6F: s.pc = s.pop() | s.pop() << 8
        elif o == 0x7F: s.setpsw(s.pop()); s.pc = s.pop() | s.pop() << 8
        elif o == 0x2E: v = s.rd(s.dp()); s.br(v != s.a)
        elif o == 0xDE: v = s.rd(s.dp(s.x)); s.br(v != s.a)
        elif o == 0x6E: a = s.dp(); v = s.rd(a) - 1 & 255; s.wr(a, v); s.br(v != 0)
        elif o == 0xFE: s.y = s.y - 1 & 255; s.br(s.y != 0)
        elif o == 0x0D: s.push(s.psw())
        elif o == 0x2D: s.push(s.a)
        elif o == 0x4D: s.push(s.x)
        elif o == 0x6D: s.push(s.y)
        elif o == 0x8E: s.setpsw(s.pop())
        elif o == 0xAE: s.a = s.pop()
        elif o == 0xCE: s.x = s.pop()
        elif o == 0xEE: s.y = s.pop()
        elif o in (0x0E, 0x4E):
            a = s.im2(); v = s.rd(a); s.nz(s.a - v & 255); s.wr(a, v | s.a if o == 0x0E else v & ~s.a)
        elif o == 0x20: s.p = 0
        elif o == 0x40: s.p = 1
        elif o == 0x60: s.c = 0
        elif o == 0x80: s.c = 1
        elif o == 0xED: s.c ^= 1
        elif o == 0xE0: s.v = s.h = 0
        elif o in (0xA0, 0xC0): pass
        elif o in (0x0A, 0x2A): b, _ = s.bit1(); s.c |= b ^ (o >> 5 & 1)
        elif o in (0x4A, 0x6A): b, _ = s.bit1(); s.c &= b ^ (o >> 5 & 1)
        elif o == 0x8A: b, _ = s.bit1(); s.c ^= b
        elif o == 0xAA: s.c, _ = s.bit1()
        elif o == 0xCA: b, v = s.bit1(); k = 1 << (v >> 13); a = v & 0x1FFF; s.wr(a, s.rd(a) & ~k | (k if s.c else 0))
        elif o == 0xEA: b, v = s.bit1(); a = v & 0x1FFF; s.wr(a, s.rd(a) ^ 1 << (v >> 13))
        else: raise ValueError('SPC700 : code %02X en %04X' % (o, s.pc - 1))

    # ---- conduite
    def run(s, cycles):
        end = s.t + cycles; step = s.step
        while s.t < end: step()
    def command(s, a, b, c, d):
        """Envoie une commande au pilote, comme le fait le processeur principal."""
        s.inp[1:] = [b, c, d]; s.inp[0] = a
        for _ in range(400000):
            s.step()
            if s.out[0] == a: break
        else: raise ValueError('le pilote sonore ne répond pas')
        s.inp[0] = 0
