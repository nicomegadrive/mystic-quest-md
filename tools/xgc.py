"""Compression des flux FM et PSG pour le pilote XGM2. Repris de ff6gen (tools/music/xgc.py, licence MIT)."""
import bisect, struct


def fm_command_size(b):
    if b == 0x0F:
        return 2
    hi = b >> 4
    if hi == 0xE:
        return 1 + 2 * ((b & 7) + 1)
    if hi == 0xF:
        return {0xF8: 2, 0xF9: 2, 0xFF: 4}.get(b, 1)
    if b in (0x64, 0x6C, 0x67, 0x6F):
        return 4
    if b in (0x61, 0x69):
        return 3
    if b in (0x60, 0x68):
        return 2
    if b in (0x65, 0x6D):
        return 2
    if b in (0x66, 0x6E):
        return 7
    return {0x0: 1, 0x1: 2, 0x2: 31, 0x3: 3, 0x8: 3, 0x9: 2, 0xA: 2, 0xB: 2, 0xC: 2, 0xD: 2}.get(hi, 1)
def fm_frame_end(b):
    return b <= 0x0F or b in (0xFF, 0xF0) or b >> 4 in (0x8, 0xB, 0xD)
def psg_command_size(b):
    if b == 0x0E:
        return 2
    if b == 0x0F:
        return 4
    return 2 if b >> 4 in (1, 2, 3) else 1
def psg_frame_end(b):
    return (b <= 0x0F or (b >> 4 == 1 and b & 1) or b >> 4 == 3 or
            (b >> 4 in (4, 5, 6, 7, 0xC, 0xD, 0xE, 0xF) and b & 8))
def frame_ends(data, size, is_end):
    out, p = [], 0
    while p < len(data):
        b = data[p]
        p += size(b)
        if is_end(b):
            out.append(p)
    return out
def pack(data, ends, base):
    data = bytes(data)
    if not data:
        return b''
    ends = sorted(set(ends))
    assert ends[-1] == len(data), 'part must end on a frame end'
    ends_set = set(ends)
    out = bytearray()
    def last_end_before(start):

        k = bisect.bisect_left(ends, start + 256) - 1
        assert k >= 0 and ends[k] > start, 'frame too large at %d' % start
        return ends[k]
    pairs = {}
    for i in range(len(data) - 1):
        pairs.setdefault(data[i:i + 2], []).append(i)
    def match(i):

        refs = pairs.get(data[i:i + 2], [])
        k = bisect.bisect_left(refs, i) - 1
        best = dist = 0
        limit = min(31, len(data) - i)
        while k >= 0 and refs[k] >= i - 256:
            r, n = refs[k], 2
            while n < limit and data[r + n] == data[i + n]:
                n += 1
            if n > best:
                best, dist = n, i - r
                if n == limit:
                    break
            k -= 1
        return best, dist
    def block(lit, length=0, distance=0):
        lit = bytes(lit)
        remain = 0x100 - ((base + len(out)) & 0xFF)
        if 1 + len(lit) + (1 if length else 0) > remain:
            n = remain - 1
            out.append(n << 5 | 1)
            out.extend(lit[:n])
            lit = lit[n:]
        if lit or length:
            out.append(len(lit) << 5 | length)
            out.extend(lit)
            if length:
                out.append(-distance & 0xFF)
    i = chunk = 0
    lit = bytearray()
    max_end = last_end_before(0)
    while i < len(data):
        if i in ends_set and i - chunk >= 32:
            if lit:
                block(lit)
                lit = bytearray()
            out.append(0)
            chunk = i
            max_end = last_end_before(i)
        length, distance = match(i) if i + 2 <= len(data) else (0, 0)
        if i + max(length, 1) > max_end:
            length = 0
        if length >= 3 and i + 2 <= len(data) and match(i + 1)[0] > length + 1:
            length = 0
        if length >= 3:
            block(lit, length, distance)
            lit = bytearray()
            i += length
        else:
            lit.append(data[i])
            i += 1
            if len(lit) == 7:
                block(lit)
                lit = bytearray()
    if lit:
        block(lit)
    out.append(0)
    out = bytes(out)
    assert unpack(out, base) == data, 'packed part does not unpack to its input'
    return out
def pack_stream(data, loop, loop_cmd, size, is_end):
    body = data[:-4]
    assert data[-4] == loop_cmd
    if loop is None:
        part = body + bytes([loop_cmd, 0xFF, 0xFF, 0xFF])
        return pack(part, frame_ends(part, size, is_end), 0)
    first = body[:loop]
    p1 = pack(first, frame_ends(first, size, is_end), 0) if first else b''
    second = body[loop:] + bytes([loop_cmd]) + struct.pack('<I', len(p1))[:3]
    return p1 + pack(second, frame_ends(second, size, is_end), len(p1))
def unpack(data, base=0):
    ring, out, p, chunk = bytearray(256), bytearray(), 0, 0
    while p < len(data):
        b = data[p]
        lit, mat = b >> 5, b & 31
        size = 1 + lit + (mat >= 2)
        assert (base + p) >> 8 == (base + p + size - 1) >> 8, 'block across a page at %d' % p
        p += 1
        if b == 0:
            assert 0 < chunk < 256, 'chunk of %d bytes' % chunk
            chunk = 0
            continue
        for v in data[p:p + lit]:
            ring[len(out) & 0xFF] = v
            out.append(v)
        p += lit
        chunk += lit
        if mat == 1:
            assert (base + p) & 0xFF == 0, 'next page mark not at a page end'
        elif mat:
            off = data[p]
            p += 1
            assert ((-off) & 0xFF or 256) <= len(out), 'match before the part start'
            s = (len(out) + off) & 0xFF
            for k in range(mat):
                v = ring[(s + k) & 0xFF]
                ring[len(out) & 0xFF] = v
                out.append(v)
            chunk += mat
        assert chunk < 256, 'chunk of %d bytes' % chunk
    assert chunk == 0, 'no end mark'
    return bytes(out)
