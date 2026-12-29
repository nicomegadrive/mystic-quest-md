"""Musiques et bruitages : partitions et sons de la ROM -> flux XGM2 (FM, PSG, échantillons) et sons PCM.

Mélodies : cinq voix FM, trois voix PSG. Percussions : échantillons du jeu, rejoués avec leur enveloppe, sur deux voix PCM.
Bruitages : rendus en exécutant le pilote d'origine (spc700.py), joués sur la troisième voix PCM.
"""
import math
import numpy as np
import akao, spc700, synth, xgc

SONGS, SFX, SAMPLES = 27, 67, 18
PCM_RATE, FPS = 13300, 60
GAIN = 9.5                          # niveau général, en dB
DRUMS = {2, 7, 11, 15, 16, 17, 18}

# Timbres FM ajustés par calcul sur le spectre des instruments du jeu (nombres > 0) et des ondes communes (< 0).
# gain, niveau de l'instrument, fréquence à la note 60 sans accord, algorithme, réaction, puis pour chaque opérateur
# multiple, niveau, vitesse et palier de chute.
PATCH = {
    1: (68.69, -11.8, 285.7, 2, 5, (1, 40, 0, 10), (5, 22, 18, 3), (2, 66, 0, 5), (1, 90, 0, 0)),
    3: (14.75, -25.8, 532.6, 5, 7, (2, 27, 9, 1), (2, 8, 7, 11), (3, 19, 12, 5), (1, 15, 9, 11)),
    4: (85.94, -21.1, 133.4, 0, 6, (2, 11, 0, 0), (10, 17, 1, 5), (7, 12, 5, 5), (1, 100, 0, 3)),
    5: (10.01, -11.4, 266.7, 4, 7, (1, 30, 10, 11), (2, 19, 0, 0), (1, 51, 1, 10), (1, 13, 0, 2)),
    6: (-1.10, -9.1, 666.7, 6, 7, (1, 17, 16, 5), (1, 24, 0, 10), (3, 17, 0, 3), (1, 4, 0, 3)),
    8: (-1.75, -8.9, 666.7, 3, 7, (1, 3, 21, 9), (1, 56, 0, 11), (1, 48, 0, 0), (1, 3, 0, 2)),
    9: (39.04, -16.1, 666.7, 4, 1, (1, 24, 0, 8), (1, 49, 0, 1), (1, 13, 0, 5), (1, 43, 21, 5)),
    10: (74.76, -12.0, 66.67, 3, 4, (9, 33, 8, 1), (9, 49, 0, 6), (1, 33, 0, 9), (3, 100, 0, 10)),
    12: (18.44, -16.7, 596.5, 4, 7, (1, 32, 1, 4), (2, 26, 6, 7), (1, 19, 16, 4), (2, 34, 12, 9)),
    13: (70.90, -14.9, 266.7, 0, 7, (3, 14, 3, 4), (8, 28, 17, 12), (1, 49, 10, 10), (1, 98, 0, 1)),
    14: (8.88, -17.7, 571.4, 0, 7, (1, 21, 15, 3), (1, 45, 3, 1), (1, 32, 3, 1), (1, 5, 0, 8)),
    -1: (58.82, -16.8, 285.7, 2, 5, (2, 25, 0, 7), (5, 24, 3, 9), (6, 60, 0, 12), (2, 77, 0, 3)),
    -2: (-3.36, -7.9, 666.7, 5, 7, (2, 30, 1, 9), (4, 34, 0, 6), (8, 42, 0, 10), (1, 0, 0, 2)),
    -4: (66.70, -9.8, 666.7, 3, 7, (1, 32, 0, 12), (2, 36, 0, 12), (1, 29, 4, 6), (1, 87, 0, 1)),
    -5: (40.41, -12.6, 285.7, 0, 7, (4, 28, 1, 4), (2, 31, 0, 10), (3, 35, 0, 12), (3, 54, 0, 12)),
    -7: (19.39, -9.8, 285.7, 2, 7, (8, 31, 0, 11), (1, 25, 0, 5), (1, 55, 0, 12), (10, 29, 0, 12)),
    -10: (71.71, -7.9, 133.3, 2, 0, (3, 55, 0, 4), (10, 42, 23, 2), (1, 34, 0, 8), (1, 95, 0, 1)),
    0: (72.68, -10.5, 285.7, 0, 0, (1, 72, 0, 6), (2, 45, 0, 0), (2, 34, 2, 2), (2, 94, 0, 1)),
}
CARRIER = (8, 8, 8, 8, 10, 14, 14, 15)
SQUARE = {0: 3, -2: 4, -4: 3, -7: 3, -1: 2, -5: 2, 6: 3, 8: 2, 13: 1, 14: 1, 9: 1}          # ce que le PSG imite le mieux
db = lambda x: 20 * math.log10(max(x, 1e-6))


class Bank:
    """Les données sonores de la ROM (banques 0D à 0F)."""
    def __init__(s, rom):
        s.rom = rom
        w = lambda a: rom.word(0xD, a)
        s.ram = bytearray(65536)                        # la mémoire du SPC700 après le démarrage
        for i in range(6):
            a, d = w(0x8008 + 2 * i), w(0x8014 + 2 * i); n = w(a)
            s.ram[d:d + n] = s.get(0xD0000 | a + 2, n)
        s.cache = {}

    def get(s, a, n):
        o = (a >> 16) * 0x8000 + (a & 0x7FFF); return s.rom.b[o:o + n]

    def block(s, table, i):
        p = s.rom.at(0xD, table + 3 * i, 3); w = p[1] | p[2] << 8; w += (w & 0xFF80) - 0xD80
        a = w << 8 | p[0]; n = int.from_bytes(s.get(a, 2), 'little'); return s.get(a + 2, n)

    def song(s, i):
        d = s.block(0xBDAE, i); w = [d[2 * k] | d[2 * k + 1] << 8 for k in range(9)]; base = w[0] - 18
        return d, base, w[:8], w[8]

    def instruments(s, i): return [s.rom.word(0xD, 0xBEA1 + 32 * i + 2 * k) for k in range(16)]

    def sample(s, k):
        """Son k (> 0 : propre au morceau, <= 0 : commun)."""
        if k not in s.cache:
            if k > 0: s.cache[k] = synth.brr(s.block(0xBDFF, k - 1), s.rom.word(0xD, 0xBE35 + 2 * (k - 1)))
            else:
                r = s.ram; a = r[0x1B00 - 4 * k] | r[0x1B01 - 4 * k] << 8; l = r[0x1B02 - 4 * k] | r[0x1B03 - 4 * k] << 8
                s.cache[k] = synth.brr(bytes(r[a:a + 4000]), l - a)
        return s.cache[k]

    def tuning(s, k): return akao.tuning(s.rom.at(0xD, 0xBE59 + 2 * (k - 1), 1)[0] if k > 0 else s.ram[0x1A00 - 2 * k])

    def adsr(s, k):
        a, b = s.rom.at(0xD, 0xBE7D + 2 * (k - 1), 2) if k > 0 else s.ram[0x1A80 - 2 * k:0x1A82 - 2 * k]
        return a & 15, a >> 4 & 7, b >> 5, b & 31


# ---------------------------------------------------------------- lecture d'une partition

class Note:
    __slots__ = 'track inst key adsr echo t0 t1 tune'.split()


def find_loop(d, base, st, end):
    """(tic de départ, longueur) de la boucle du morceau, ou None s'il s'arrête."""
    p = akao.Player(d, base, st, end); seen = [{} for _ in p.v]; found = [None] * len(p.v); t = 0
    while t < 40000 and not all(found[k] or not v.on for k, v in enumerate(p.v)):
        p.acc = 256; p.frame(); t += 1
        for k, v in enumerate(p.v):
            if v.on and not found[k]:
                key = v.pc, v.wait, v.inst, v.oct, int(v.vol.v), tuple(tuple(l[:2]) for l in v.loops[-1:])
                if key in seen[k]: found[k] = seen[k][key], t - seen[k][key]
                else: seen[k][key] = t
    L = [f for f in found if f]
    if not L: return None
    n = math.lcm(*(l for _, l in L)); m = max(l for _, l in L)
    return max(a for a, _ in L), n if n <= 32000 else m


def read(bank, i):
    """Rend (notes, courbes par voix et par image, début de boucle, nombre d'images)."""
    d, base, st, end = bank.song(i); loop = find_loop(d, base, st, end); ins = bank.instruments(i)
    p = akao.Player(d, base, st, end); notes = []; cur = {}; tick = f = 0; frame = 0
    curves = {v.i: [] for v in p.v}; start = None
    while True:
        ev = p.frame(); f += 1
        if p.ticked: tick += 1
        now = int(f * akao.FRAME * FPS)
        for v, k in ev:
            n = cur.pop(v.i, None)
            if n: n.t1 = now
            if k == 'on':
                n = Note(); n.track, n.key, n.echo, n.t0, n.t1 = v.i, v.key, v.echo, now, None
                n.inst = ins[v.inst - 32] if 32 <= v.inst < 48 else -v.inst if v.inst < 12 else 0
                n.adsr = tuple(a if b is None else b & m for a, b, m in zip(bank.adsr(n.inst), v.adsr, (15, 7, 7, 31)))
                n.tune = bank.tuning(n.inst) * akao.tuning(v.tune)
                notes.append(n); cur[v.i] = n
        if loop and tick >= loop[0] and start is None: start = now
        if now > frame:
            for v in p.v:
                c = curves[v.i]
                while len(c) < now: c.append((v.vol.v * p.master / 65025, v.pan.v, v.pitch()))
            frame = now
        if loop and tick >= loop[0] + loop[1]: break
        if not loop and all(not v.on for v in p.v) or f > 200000: break
    total = max(now, 1) if loop else now + 30
    if loop and start >= total: start = max(0, total - 1)
    for n in notes:
        if n.t1 is None: n.t1 = total
        n.t1 = min(max(n.t1, n.t0 + 1), total)
    for c in curves.values():
        while len(c) < total + 1: c.append(c[-1] if c else (0, 128, 1))
    return [n for n in notes if n.t0 < total], curves, start, total


# ---------------------------------------------------------------- conversion vers les puces de la Mega Drive

def side(pan): return 2 if pan <= 80 else 1 if pan >= 176 else 3               # 2 gauche, 1 droite
def level(c): return db(c[0]) + (0 if side(c[1]) != 3 else -6) + GAIN          # la SNES renforce les sons placés sur un côté


def eg(rate):
    """Vitesse de chute de l'YM2612 la plus proche de rate (dB par seconde)."""
    if rate < 1: return 0
    speed = lambda d: 17755 / 2 ** (11 - (2 * d + 1 >> 2)) * (4 + (2 * d + 1 & 3)) / 8 * 0.09375
    return min(range(1, 32), key=lambda d: abs(math.log(speed(d) / rate)))


ATTACK = (4100, 2600, 1500, 1000, 640, 380, 260, 160, 96, 64, 40, 24, 16, 10, 6, 0)
def attack(ar):
    t = ATTACK[ar]
    return 31 if t < 7 else min(range(4, 31), key=lambda a: abs(math.log(8212 / 2 ** ((2 * a - 3) / 4) / t)))


def fm_patch(inst, adsr, echo):
    """30 registres (ordre du pilote XGM2), indices et niveaux de base des porteuses, gain."""
    gain, lvl, _, alg, fb, *ops = PATCH[inst]; car = CARRIER[alg]
    low = min(ops[k][1] for k in range(4) if car >> k & 1)
    ar, dr, sl, sr = adsr; fall = lambda r: 1085.7 / synth.PERIOD[r] if r else 0
    regs = [[0] * 4 for _ in range(7)]; tls = []
    for slot, k in enumerate((0, 2, 1, 3)):
        mul, tl, d1, s1 = ops[k]; d2, rr = 0, 15
        a = 31
        if car >> k & 1:
            tl -= low; a = attack(ar)
            if sl < 7: d1, s1 = eg(fall(dr * 2 + 16)), min(14, round(-db((sl + 1) / 8) / 3))
            d2 = eg(fall(sr)); rr = 8 if echo else 10
            tls.append((slot, tl))
        regs[0][slot] = mul; regs[1][slot] = min(127, tl); regs[2][slot] = a; regs[3][slot] = d1; regs[4][slot] = d2; regs[5][slot] = s1 << 4 | rr
    return [v for r in regs for v in r] + [fb << 3 | alg, 0xC0], tls, gain - low * 0.75 + lvl


def fnum(f):
    b = 0
    while b < 7 and f * 144 * 2 ** 20 / 7670453 / 2 ** (b - 1) >= 1290: b += 1
    return b << 11 | min(2047, int(round(f * 144 * 2 ** 20 / 7670453 / 2 ** (b - 1))))


def waits(n, short, long, base):
    """Attente de n images (n > 0)."""
    out = b''
    while n:
        if n >= base + 256: out += bytes([long, 255]); n -= base + 255
        elif n >= base: out += bytes([long, n - base]); n = 0
        else: out += bytes([n - 1]); n = 0
    return out


def stream(frames, total, start, short, long, base, end):
    """Assemble les commandes par image ; rend (données, position de la boucle)."""
    out = b''; loop = None; f = 0
    marks = sorted(set(frames) | {0} | ({start} if start is not None else set())); marks = [m for m in marks if m < total] + [total]
    for a, b in zip(marks, marks[1:]):
        if a == start: loop = len(out)
        d = b''.join(frames.get(a, []))
        # le tampon du pilote fait 256 octets : une image trop longue déborde sur la suivante
        out += d + waits(b - a, short, long, base)
    return out + bytes([end]) + b'\0\0\0', loop


class Drums:
    """Échantillons de percussion, partagés entre les morceaux."""
    def __init__(s, bank): s.bank, s.id, s.data = bank, {}, []
    def get(s, n, vol):
        lv = max(-20, min(8, 4 * round(vol / 4))); ln = n.t1 - n.t0; ln = 6 if ln <= 6 else min(48, 12 * math.ceil(ln / 12))
        key = n.inst, round(n.tune, 2), n.key, n.adsr, lv, ln
        if key not in s.id:
            c = synth.Channel(); c.key_on(s.bank.sample(n.inst), n.adsr); out = []; st = 2 ** ((n.key - 60) / 12) * n.tune
            for f in range(int(ln / FPS / akao.FRAME) + 12):
                if f == int(ln / FPS / akao.FRAME): c.key_off()
                out.append(c.frame(st))
            pcm = synth.to_pcm(np.concatenate(out), PCM_RATE, 10 ** (lv / 20))
            if pcm in s.data: s.id[key] = s.data.index(pcm) + 1
            else: s.data.append(pcm); s.id[key] = len(s.data)
        return s.id[key]


def convert(bank, i, drums):
    notes, curves, start, total = read(bank, i)
    fm, psg = {}, {}
    put = lambda d, f, b: d.setdefault(f, []).append(bytes(b))
    put(fm, 0, [0xFC])                                                          # voix 6 : échantillons
    tracks = {}
    for n in notes:
        if n.inst in PATCH: tracks.setdefault(n.track, []).append(n)
    # au-delà de cinq mélodies, celles qui s'y prêtent le mieux passent sur le PSG
    freq = lambda n: PATCH[n.inst][2] * n.tune * 2 ** ((n.key - 60) / 12)
    def fit(t):
        L = tracks[t]
        return sum(SQUARE.get(n.inst, 0) - (4 if freq(n) < 112 else 0) - 3 * curves[t][n.t0][0] for n in L) / len(L) - len(L) / 5000
    order = sorted(tracks, key=fit, reverse=True); on_psg = order[:max(0, len(order) - 5)][:3]; on_fm = [t for t in sorted(tracks) if t not in on_psg][:5]
    for ch, t in zip((0, 1, 2, 4, 5), on_fm):
        part = fm_part(tracks[t], curves[t], ch, start, freq)
        for f, b in part: put(fm, f, b)
    for ch, t in enumerate(on_psg):
        for f, b in psg_part(tracks[t], curves[t], ch, start, total, freq): put(psg, f, b)
    # souffles longs (vagues, vent) : le bruit du PSG
    long = [n for n in notes if n.inst == 16 and n.t1 - n.t0 > 90]
    for f, b in noise_part(bank, long, curves, start, total): put(psg, f, b)
    # percussions : la voix libre depuis le plus longtemps
    busy = [-1, -1]
    for n in sorted((n for n in notes if n.inst in DRUMS and n not in long), key=lambda n: (n.t0, -curves[n.track][n.t0][0])):
        v = level(curves[n.track][n.t0])
        if v < -20: continue
        ch = busy.index(min(busy))
        if busy[ch] == n.t0: continue
        busy[ch] = n.t0
        put(fm, n.t0, [0x18 | ch, drums.get(n, v)])
    a = stream(fm, total, start, 15, 0x0F, 16, 0xFF); b = stream(psg, total, start, 14, 0x0E, 15, 0x0F)
    return a, b, (len(on_fm), len(on_psg), total / FPS)


def fm_part(notes, curve, ch, start, freq):
    port = ch >> 2; c = ch & 3; x = port << 2 | c; out = []
    have = tl_have = pan_have = f_have = None; on = False
    ev = sorted(notes, key=lambda n: n.t0)
    for k, n in enumerate(ev):
        end = min(n.t1, ev[k + 1].t0 if k + 1 < len(ev) else n.t1)
        if end <= n.t0: continue
        regs, tls, gain = fm_patch(n.inst, n.adsr, n.echo); sig = n.inst, n.adsr, n.echo
        for f in range(n.t0, end):
            if f == start and f > n.t0: continue
            v, pan, bend = curve[f]; att = max(0, round(-(level(curve[f]) + gain) / 0.75)); s = side(pan); fn = fnum(freq(n) * bend)
            cmd = []
            if f == n.t0:
                if start is not None and f >= start > (ev[k - 1].t0 if k else -1): have = None              # après la boucle, tout réécrire
                if have != sig:
                    if on: cmd.append(0x40 | x)
                    r = regs[:]
                    for slot, b in tls: r[4 + slot] = min(127, b + att)
                    r[29] = s << 6; cmd += [0x20 | x] + r; have, tl_have, pan_have = sig, att, s
                    off = 0
                else: off = 0x4000 if on else 0
                if pan_have != s: cmd.append((0x70 if port else 0x60) | s << 2 | c); pan_have = s
                if tl_have != att:
                    for slot, b in tls: cmd += [0x90 | slot << 2 | c, min(127, b + att) << 1 | port]
                    tl_have = att
                w = fn | 0x8000 | off; cmd += [0x30 | x, w >> 8, w & 255]; f_have = fn; on = True
            else:
                if pan_have != s: cmd.append((0x70 if port else 0x60) | s << 2 | c); pan_have = s
                if tl_have != att:
                    for slot, b in tls: cmd += [0x90 | slot << 2 | c, min(127, b + att) << 1 | port]
                    tl_have = att
                if f_have != fn: cmd += [0x30 | x, fn >> 8, fn & 255]; f_have = fn
            if cmd: out.append((f, cmd))
        if k + 1 >= len(ev) or ev[k + 1].t0 > end: out.append((end, [0x40 | x])); on = False
    return out


def psg_part(notes, curve, ch, start, total, freq):
    out = []; vol_have, f_have = 15, None; ev = sorted(notes, key=lambda n: n.t0)
    for k, n in enumerate(ev):
        stop = ev[k + 1].t0 if k + 1 < len(ev) else total; env = synth.Env(*n.adsr); lvl = PATCH[n.inst][1]
        ref = {-1: -1, 6: 0}.get(n.inst, 0)
        for f in range(n.t0, min(stop, n.t1 + 30)):
            if f == start: vol_have = f_have = None
            if f < n.t1:
                for _ in range(17): e = env.step()
                last = db(e)
            else: last -= 150 / FPS if n.echo else 25
            v, pan, bend = curve[min(f, n.t1 - 1)]
            a = max(0, min(15, round((-9.7 - 1.5 - (db(v) - (6 if side(pan) == 3 else 3) + GAIN + lvl + ref + last)) / 2)))
            p = max(1, min(1023, round(3579545 / 32 / (freq(n) * bend)))); cmd = []
            if p != f_have and a < 15: cmd += [0x20 | ch << 2 | p >> 8, p & 255]; f_have = p
            if a != vol_have: cmd.append(0x80 | ch << 4 | a); vol_have = a
            if cmd: out.append((f, cmd))
            if a == 15 and f >= n.t1: break
        if vol_have != 15 and stop > min(stop, n.t1 + 30) - 1 and (k + 1 == len(ev) or ev[k + 1].t0 > min(stop, n.t1 + 30)):
            out.append((min(stop, n.t1 + 30), [0x8F | ch << 4])); vol_have = 15
    return out


def noise_part(bank, notes, curves, start, total):
    if not notes: return []
    best = [-99.0] * (total + 1); x, _ = bank.sample(16); rms = db(float(np.sqrt((x * x).mean())) / 32768)
    for n in notes:
        env = synth.Env(*n.adsr); f = n.t0
        while f < total:
            if f == n.t1: env.rel = True
            for _ in range(17): e = env.step()
            if env.rel and e <= 0: break
            best[f] = max(best[f], db(e) + level(curves[n.track][min(f, n.t1 - 1)]) + rms); f += 1
    # écriture directe : par la commande de hauteur (2x), le pilote écrit deux octets, et le second remet le bruit en mode périodique, un bourdon à 437 Hz
    out = [(0, [0x10, 0xE6])]; have = None
    for f in range(total):
        if f == start: have = None
        a = max(0, min(15, round((-14 - best[f]) / 2)))
        if a != have: out.append((f, [0xB0 | a])); have = a
    return out


def build_music(bank, log=lambda *a: None):
    """Fichier XGM2 compilé à plusieurs pistes."""
    drums = Drums(bank); parts = []
    for i in range(SONGS):
        a, b, info = convert(bank, i, drums)
        fm = xgc.pack_stream(a[0], a[1], 0xFF, xgc.fm_command_size, xgc.fm_frame_end); ps = xgc.pack_stream(b[0], b[1], 0x0F, xgc.psg_command_size, xgc.psg_frame_end)
        parts.append((fm + bytes(-len(fm) % 256), ps + bytes(-len(ps) % 256))); log(i, info, len(fm), len(ps))
    if len(drums.data) > 247: raise ValueError('trop de percussions : %d' % len(drums.data))
    words = lambda L, n: b''.join(int(v).to_bytes(2, 'little') for v in L + [0xFFFF] * (n - len(L)))
    def table(sizes):
        t = [0]
        for z in sizes: t.append(t[-1] + z // 256)
        return t
    sid = table([len(d) for d in drums.data]); f = table([len(p[0]) for p in parts]); g = table([len(p[1]) for p in parts])
    head = bytes([0x10, 0x0A]) + words([sid[-1], f[-1], g[-1]], 3) + words(sid, 252) + words(f[:-1], 128) + words(g[:-1], 128)
    assert len(head) == 0x400
    log('percussions', len(drums.data), sid[-1] // 4, 'Ko, FM', f[-1] // 4, 'Ko, PSG', g[-1] // 4, 'Ko')
    return head + b''.join(drums.data) + b''.join(p[0] for p in parts) + b''.join(p[1] for p in parts)


# ---------------------------------------------------------------- bruitages

def render_sfx(bank, n):
    spc = spc700.Spc(bank.ram, 0x200); spc.run(600000); spc.log = []; t0 = spc.t
    # 65, 66 : curseur et lettre des menus (00:B91C, B926)
    spc.command(*((2, n, 0x0F, 0x88) if n < 65 else (0x10 + n - 65, 0, 0, 0))); r = spc.reg; ch = [synth.Channel() for _ in range(8)]; reg = bytearray(r); out = []; k = 0; quiet = 0
    for f in range(int(4 / akao.FRAME)):
        spc.run(t0 + (f + 1) * spc.TICK - spc.t); y = np.zeros(synth.FR, np.float32); kon = koff = 0
        for _, a, v in spc.log:
            if a == 0x4C: kon |= v
            elif a == 0x5C: koff |= v & ~kon; reg[a] = v
            else: reg[a] = v
        spc.log = []
        for v in range(8):
            q = v * 16
            if koff >> v & 1: ch[v].key_off()
            if kon >> v & 1:
                a, b = reg[q + 5], reg[q + 6]; src = reg[q + 4]
                if src < 12: ch[v].key_on(bank.sample(-src), (a & 15, a >> 4 & 7, b >> 5, b & 31))
            if ch[v].env:
                s8 = akao.s8; vol = (abs(s8(reg[q])) + abs(s8(reg[q + 1]))) / 128
                y += ch[v].frame((reg[q + 2] | (reg[q + 3] & 63) << 8) / 4096, reg[0x6C] & 31 if reg[0x3D] >> v & 1 else None) * vol
        out.append(y); quiet = 0 if any(c.env for c in ch) or f < 20 else quiet + 1
        if quiet > 60: break
    y = np.concatenate(out); m = np.nonzero(np.abs(y) > 40)[0]
    return y[max(0, m[0] - 32):m[-1] + 200] if len(m) else y[:0]


def build_sfx(bank):
    """Rend (données, [(position, longueur)])."""
    data, table = b'', []
    for n in range(SFX):
        y = render_sfx(bank, n) if n else []
        p = synth.to_pcm(y, PCM_RATE, 4.0) if len(y) else b''
        table.append((len(data), len(p))); data += p
    return data, table


if __name__ == '__main__':
    import sys, ffmq
    b = Bank(ffmq.Rom(open(sys.argv[1], 'rb').read()))
    open(sys.argv[2], 'wb').write(build_music(b, print))
    d, t = build_sfx(b); print('bruitages', len(d) // 1024, 'Ko')
