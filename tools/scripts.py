"""Scripts de FFMQ (03:D5E5 dialogues, 03:BB81 cases). Tailles des commandes : ScriptsInterpreter.cs de FFMQRando.
Les scripts sont suivis au moment de la conversion, avec les drapeaux du début de partie."""
import re

CHARS = {0x01: '\n', 0x02: '\n', 0x36: '\f', 0xCE: '!', 0xCF: '?', 0xD0: ',', 0xD1: "'", 0xD2: '.', 0xD3: '"', 0xD4: '"',
         0xD5: '."', 0xD6: ';', 0xD7: ':', 0xD8: '...', 0xD9: '/', 0xDA: '-', 0xDB: '&', 0xDC: '>', 0xDD: '%', 0xFF: ' '}
for i in range(10): CHARS[0x90 + i] = chr(48 + i)
for i in range(26): CHARS[0x9A + i] = chr(65 + i); CHARS[0xB4 + i] = chr(97 + i)

# commande -> nombre d'octets d'arguments
SIZE1 = {7: 3, 8: 2, 9: 3, 10: 2, 11: 3, 12: 3, 13: 4, 14: 5, 15: 2, 16: 2, 17: 2, 18: 2, 19: 1, 20: 1, 21: 2, 22: 2, 23: 1, 26: 1, 27: 1, 29: 1, 30: 1, 31: 1, 32: 1, 35: 1, 36: 4, 37: 1, 38: 3, 39: 1, 40: 1, 41: 1, 43: 1, 44: 2, 45: 2, 46: 3}
SIZE5 = {79: 2, 80: 2, 1: 2, 2: 3, 4: 3, 5: 3, 6: 3, 7: 3, 9: 3, 11: 3, 12: 3, 13: 3, 14: 2, 18: 3, 19: 3, 20: 3, 21: 3, 24: 3, 29: 3, 30: 3, 36: 5, 39: 1, 41: 2, 43: 3, 44: 2, 45: 2, 46: 2, 53: 1, 54: 7, 58: 2, 59: 1, 60: 2, 61: 3, 64: 2, 66: 2, 67: 3, 68: 2, 69: 2, 70: 2, 71: 1, 72: 2, 73: 3, 74: 2, 75: 2, 76: 2, 77: 1, 78: 2, 80: 2, 81: 1, 82: 2, 83: 2, 84: 2, 85: 1, 86: 2, 87: 2, 88: 2, 90: 2, 91: 3, 92: 2, 93: 2, 94: 2, 95: 1, 96: 2, 97: 3, 98: 2, 99: 2, 100: 2, 101: 1, 102: 2, 103: 3, 104: 2, 105: 2, 106: 2, 107: 1, 108: 1, 110: 3, 114: 1, 115: 1, 117: 1, 120: 3, 121: 3, 122: 3, 123: 3, 124: 3, 125: 3, 128: 3, 129: 3, 130: 3, 131: 2, 132: 2, 133: 4, 134: 4, 135: 4, 136: 2, 137: 2, 142: 2, 143: 2, 144: 2, 145: 2, 146: 4, 147: 4, 148: 4, 149: 4, 150: 4, 151: 4, 152: 4, 153: 4, 154: 4, 155: 4, 156: 4, 157: 4, 158: 4, 159: 4, 160: 4, 161: 4, 162: 4, 163: 4, 164: 4, 165: 4, 166: 4, 167: 4, 168: 4, 169: 4, 170: 4, 171: 4, 172: 4, 173: 4, 174: 4, 175: 4, 176: 4, 177: 4, 178: 4, 179: 4, 180: 4, 181: 4, 182: 4, 183: 4, 184: 4, 185: 4, 186: 4, 187: 4, 188: 4, 189: 4, 190: 4, 191: 4, 192: 4, 193: 4, 194: 5, 195: 5, 196: 5, 197: 5, 198: 5, 199: 5, 200: 5, 201: 5, 202: 5, 203: 5, 204: 5, 205: 5, 206: 2, 207: 2, 209: 1, 210: 1, 213: 1, 218: 1, 219: 1, 220: 1, 222: 1, 225: 1, 228: 2, 230: 1, 233: 1, 234: 1, 236: 5, 237: 3, 238: 3, 239: 3, 240: 1, 241: 5, 242: 6, 243: 7, 244: 3, 245: 3, 246: 3, 249: 2, 252: 3, 253: 3, 254: 3, 255: 3}
STR = 0x30


def flag_bit(flags, n): return flags[n >> 3] >> (7 - (n & 7)) & 1


class Names:
    def __init__(self, rom):
        self.rom = rom

    def text(self, off, n):
        out = ''
        for c in self.rom.b[off:off + n]: out += CHARS.get(c, '') if c >= 0x80 else ''
        return ' '.join(out.split())

    def item(self, i): return self.text(0x64120 + 12 * i, 12)
    def location(self, i): return self.text(0x63ED0 + 16 * i, 16)


class VM:
    """Suit un script sans l'exécuter vraiment : texte affiché, premier téléporteur rencontré."""
    COMPANION = {0: 'Benjamin', 1: 'Kaeli', 2: 'Tristam', 3: 'Phoebe', 4: 'Reuben'}

    def __init__(self, rom, flags, names, other=False):
        self.rom, self.flags, self.names, self.other = rom, bytearray(flags), names, other
        self.out, self.tele, self.steps, self.stop, self.unknown = [], None, 0, False, set()

    def put(self, s):
        if sum(map(len, self.out)) < 900: self.out.append(s)

    def go(self, n, t):
        """action : octet bas = numéro, octet haut = type ; 0, 1, 2, 3 et 6 sont des téléporteurs"""
        if t in (0, 1, 2, 3, 6) and self.tele is None: self.tele = (n, t)

    def cond(self, truth): return truth != self.other

    def run(self, bank, pc, end=None, depth=0):
        rom = self.rom
        b = lambda n=0: rom.at(bank, pc + n, 1)[0]
        w = lambda n=0: rom.word(bank, pc + n)
        if depth > 12: return
        while not self.stop and (end is None or pc < end):
            self.steps += 1
            if self.steps > 4000 or pc > 0xFFF0: self.stop = True; return
            c = b(); pc += 1
            if c >= 0x80: self.put(CHARS.get(c, '')); continue
            if c == 0x36: self.put('\f'); continue
            if c >= STR: self.word(c - STR, depth); continue
            if c == 0x00 or c == 0x04: return
            if c in (1, 2, 6): self.put('\n'); continue
            if c == 0x07: a, k = w(), b(2); pc += 3; self.run(k, a, None, depth + 1); continue
            if c == 0x08: a = w(); pc += 2; self.run(bank, a, None, depth + 1); continue
            if c == 0x0A: pc = w(); continue
            if c == 0x0B: pc = w(1) if self.cond(False) else pc + 3; continue
            if c in (0x23, 0x2B):
                n = b(); pc += 1
                m = 0x80 >> (n & 7)
                self.flags[n >> 3] = self.flags[n >> 3] | m if c == 0x23 else self.flags[n >> 3] & ~m
                continue
            if c == 0x2E: pc = w(1) if self.cond(bool(flag_bit(self.flags, b()))) else pc + 3; continue
            if c == 0x1D: self.put(self.COMPANION.get(b(), '')); pc += 1; continue
            if c == 0x1E: self.put(self.names.item(b())); pc += 1; continue
            if c == 0x1F: self.put(self.names.location(b())); pc += 1; continue
            if c == 0x20: self.put(self.names.text(0x64BA0 + 16 * b(), 16)); pc += 1; continue
            if c == 0x2A:
                while w() != 0xFFFF and pc < 0xFFF0:
                    if w() == 0x2712: self.go(b(2), b(3)); pc += 2
                    else: self.go(b(), b(1))
                    pc += 2
                pc += 2; continue
            if c == 0x2C: self.go(b(), b(1)); pc += 2; continue
            if c == 0x05:
                c = b(); pc += 1
                if c == 0x02: a, k = w(), b(2); bank, pc = k, a; continue
                if c == 0x0E: a = w(); pc += 2; self.run(bank, a, None, depth + 1); continue
                if c == 0x0B: pc = w(1) if self.cond(not flag_bit(self.flags, b())) else pc + 3; continue
                if c in (0x12, 0x13):
                    t = bool(flag_bit(self.flags, b())) == (c == 0x12); a = w(1); pc += 3
                    if t: self.run(bank, a, None, depth + 1)
                    continue
                if c == 0x0C: pc = w(1) if self.cond(False) else pc + 3; continue
                if c == 0x0D: pc = w(1) if self.cond(True) else pc + 3; continue       # objet non possédé
                if c == 0x15: a = w(1); pc += 3; self.run(bank, a, None, depth + 1); continue
                pc += SIZE5.get(c, 0); continue
            pc += SIZE1.get(c, 0)

    def word(self, n, depth):
        """dictionnaire de 03:BA35 : chaînes précédées de leur longueur, qui peuvent contenir des commandes"""
        p = 0xBA35
        for _ in range(n): p += 1 + self.rom.at(3, p, 1)[0]
        ln = self.rom.at(3, p, 1)[0]
        self.run(3, p + 1, p + 1 + ln, depth + 1)

    def text(self):
        s = ''.join(self.out).replace('\r', '')
        pages = []
        for page in s.split('\f'):
            words = ' '.join(page.replace('\n', ' ').split())
            if words and any(ch.isalpha() for ch in words): pages.append(words)
        return pages


def talk(rom, flags, names, n):
    v = VM(rom, flags, names)
    v.run(3, rom.word(3, 0xD5E5 + 2 * n))
    return v.text()


def tile_teleporter(rom, flags, names, n):
    for other in (False, True):
        v = VM(rom, flags, names, other)
        v.run(3, rom.word(3, 0xBB81 + 2 * n))
        if v.tele: return v.tele
    return None
