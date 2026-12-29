"""Ce qui bouge : sols animés, couleurs qui pulsent, outils du héros, effets des combats.
Formats lus dans le désassemblage de ffmq-info : 07:9030 (tuiles), 01:A2A6 et A34B (couleurs), 01:9787 et 952F (outils, scripts en 00:F13C-F700),
02:E782 et EB55 (effets : scripts 0B:EB4C, images 0B:F08F, tuiles 06:BFC1)."""
import numpy as np
import ffmq

N_FX = 0x45


def tile_tracks(rom, n):
    """animation n des tuiles d'un décor -> [(tuile, période, type, liste)] ; types : 0 liste de tuiles, 1 à 4 rotation droite, gauche, haut, bas"""
    if not n: return []
    p, out = 0xD500 + rom.word(0x0C, 0xD4E4 + 2 * n), []
    first = rom.at(0x0C, p, 2); p += 2
    for k in range(8):
        t = []
        while rom.at(0x0C, p, 1)[0] != 0xFF: t.append(rom.at(0x0C, p, 1)[0]); p += 1
        p += 1
        base = first[k >> 2]
        if len(t) > 1 and base != 0xFF: out.append((base + (k & 3), t[0], t[1], t[3:] if t[1] == 0 else []))
    return out


def frames(px, t, kind, seq):
    if kind == 0: return [px[v] for v in seq]
    step = {1: (1, 1), 2: (1, -1), 3: (0, -1), 4: (0, 1)}[kind]
    return [np.roll(px[t], step[1] * i, axis=step[0]) for i in range(8)]


def glow_tracks(rom, area, sprites):
    """couleurs animées d'une zone : {numéro 1-7: (période, couleurs SNES)} de la palette 7 du décor ou 5 des sprites"""
    if not area.raw[4] & 0x20: return {}
    n = rom.at(0x0C, 0xD666 + 2 * (area.raw[3] & 15) + sprites, 1)[0] & 15
    p = (0xD72F if sprites else 0xD694) + rom.word(0x0C, (0xD727 if sprites else 0xD686) + 2 * n)
    out = {}
    for c in range(1, 8):
        t = []
        while rom.at(0x0C, p, 1)[0] != 0xFF: t.append(rom.at(0x0C, p, 1)[0]); p += 1
        p += 1
        if len(t) > 2 and len(set(t[2:])) > 1: out[c] = t[0], [tuple(int(v) for v in ffmq.bgr555(rom.at(5, 0x8A80 + 2 * i, 2))[0]) for i in t[2:]]
    return out


def tools(rom):
    """tuiles 0x10-0x6F du héros (04:9A20, CA20) puis les trois jeux d'outils (épée et hache, griffe, bombes) ; couleurs 0-7"""
    return np.concatenate([ffmq.tiles3bpp(rom.at(4, 0x9A20, 24 * 16)), ffmq.tiles3bpp(rom.at(4, 0xCA20, 24 * (80 + 60)))])


def digits(rom): return ffmq.tiles3bpp(rom.at(9, 0xFB9D, 24 * 10))


def fx_script(rom, n):
    """[(commande, valeur)] ; 02:F1FE"""
    p, out = 0xEB4C + rom.word(6, 0xFBC1 + 4 * n), []
    while True:
        a, b = rom.at(0x0B, p, 2); p += 2
        out.append((a, b))
        if a == 0xFF or len(out) > 100: return out


def fx_palette(rom, n): return ffmq.bgr555(rom.at(9, 0x82C0 + 16 * rom.at(6, 0xFBC3 + 4 * n, 1)[0], 16))


def fx_image(rom, n):
    """image 64x64 : des morceaux de 8x16 posés sur une grille de 8x8"""
    p, base = rom.word(0x0B, 0xF08F + 4 * n) + 2, rom.word(0x0B, 0xF091 + 4 * n) & 255
    out, at = np.zeros((80, 64), np.uint8), 0
    while at < 56:
        b = rom.at(0x0B, p, 1)[0]; p += 1
        run = b & 63 if b & 0x80 else 1
        if b & 0xC0 == 0xC0: at += run; continue
        if b & 0x80: b = rom.at(0x0B, p, 1)[0]; p += 1
        t = ffmq.tiles3bpp(rom.at(6, (0xEFC1 if n >= 0xC8 else 0xBFC1) + (base + (b & 31) & 255) * 0x30, 48))
        if b & 0x20: t = t[:, :, ::-1]
        if b & 0x40: t = t[:, ::-1]
        for _ in range(run):
            if at >= 56: break
            y, x = at // 8 * 8, at % 8 * 8
            out[y:y + 8, x:x + 8], out[y + 8:y + 16, x:x + 8] = t[0], t[1]
            at += 1
    return out[:64]
