# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""made-up xbes n trainers for test.py n trainer.py, n a look at what an xbe's header points to"""
import struct

P = lambda x: struct.pack('<I', x & 0xFFFFFFFF)
U = lambda d, a: struct.unpack_from('<I', d, a)[0]
KEY = 0xA8FC57AB


def small_xbe(room=0x1000, logo=0x80):
    d = bytearray(0x3000)
    d[:4] = b'XBEH'
    for at, v in ((0x104, 0x10000), (0x108, 0x400), (0x10C, 0x4000), (0x118, 0x10200), (0x11C, 2), (0x120, 0x10300), (0x128, 0x11000 ^ KEY), (0x118, 0x10200)):
        d[at:at + 4] = P(v)
    d[0x200:0x204] = P(0x1D0 - 0x100); d[0x208:0x20C] = P(0x544C0001)
    for i, (flags, va, size, raw) in enumerate(((6, 0x11000, 0x1000, 0x1000), (3, 0x12000, 0x1800, 0x2000))):
        d[0x300 + i * 56:0x300 + i * 56 + 36] = P(flags) + P(va) + P(size) + P(raw) + P(0x1000) + P(0x10380 + i * 6) + P(0) + P(0x10370 + i * 2) + P(0x10372 + i * 2)
    # counters, names, versions, a path n the name in it, n the logo
    d[0x380:0x38C] = b'.text\0.data\0'
    d[0x38C:0x3AC] = bytes(range(1, 33)); d[0x160:0x170] = P(2) + P(0x1038C) + P(0x1038C) + P(0x1039C)
    d[0x3AC:0x3B7] = b'C:\\ab\\c.exe'[:10] + b'\0'; d[0x14C:0x158] = P(0x103AC) + P(0x103B2) + P(0)
    if room: d[0x178:0x178 + logo] = b'\x55' * logo; d[0x170:0x178] = P(0x10178) + P(logo)
    return d


def etm(code, switches=1, ids=(0x544C0001,), wants=0, texts=None):
    head = 0x1E if wants else 0x1A
    body = bytearray(head)
    at_switches = len(body); body += bytes(switches)
    names = len(body)
    texts = texts or ['A Game', 'somebody'] + ['cheat %d' % i for i in range(switches)]
    body += bytes(4 * len(texts) + 4)
    for i, t in enumerate(texts):
        body[names + i * 4:names + i * 4 + 4] = P(len(body)); body += t.encode() + b'\0'
    at_ids = len(body)
    for i in range(3):
        body += P(ids[i] if i < len(ids) else 0)
    if wants:
        at_wants = len(body); body += bytes(24)
    start = len(body); body += code(at_switches, at_wants if wants else 0)
    body[0x0A:0x16] = P(at_switches) + P(names) + P(at_ids)
    if wants:
        body[0x16:0x1E] = P(at_wants) + P(start)
    else:
        body[0x16:0x1A] = P(start)
    return bytes(body)


def scramble(plain):
    d = bytearray(b'\x5A\x11\x22\x33' + b'ABCDEF-1234\0' + b'hello scroller, long enough to go on for a bit\0' + plain)
    first, total, n = d[0], 0, len(d)
    for i in range(4, n):
        d[i] = ((d[i] + (total & 255)) & 255) ^ first
        total += 3 + (n - i)
    key = ((d[0x27] + d[0x2F] + d[0x37]) & 255) * 0xFFFFFF
    d[:4] = P(U(d, 0) ^ key)
    return bytes(d)


def text(d, p):
    a = p - U(d, 0x104)
    return bytes(d[a:d.index(b'\0', a)])


def inside(d):
    """all that the header points to, n checks that nothing in it is on top of something else"""
    base, n, t = U(d, 0x104), U(d, 0x11C), U(d, 0x120) - U(d, 0x104)
    s = [struct.unpack_from('<9I20s', d, t + i * 56) for i in range(n)]
    libs = U(d, 0x160) * 16
    used, a = [(t, t + n * 56), (0, 0x178), (U(d, 0x118) - base, U(d, 0x118) - base + min(U(d, U(d, 0x118) - base), 0x1D0))], []
    for f, z in ((0x14C, 1), (0x150, 1), (0x154, 2), (0x164, 0), (0x168, 0), (0x16C, 0)):
        p = U(d, f) - base
        if not 0 < p < U(d, 0x108): a.append(None); continue
        if z == 2:
            e = p
            while d[e:e + 2] != b'\0\0': e += 2
            e += 2
        else: e = d.index(b'\0', p) + 1 if z else p + (libs if f == 0x164 else 16)
        a.append(bytes(d[p:e]))
        if f in (0x14C, 0x154, 0x164): used.append((p, e))
    names = [text(d, q[5]) for q in s]
    used += [(q[5] - base, q[5] - base + len(k) + 1) for q, k in set(zip(((0,) * 5 + (q[5],) for q in s), names))]
    count = sorted({p for q in s for p in q[7:9]})
    used += [(p - base, p - base + 2) for p in count]
    if U(d, 0x174): used.append((U(d, 0x170) - base, U(d, 0x170) - base + U(d, 0x174)))
    used.sort()
    clash = [(hex(p[0]), hex(p[1]), hex(q[0]), hex(q[1])) for p, q in zip(used, used[1:]) if p[1] > q[0]]
    return a, [(q[:5], k, q[6], count.index(q[7]), count.index(q[8]), q[9]) for q, k in zip(s, names)], clash, max(q[1] for q in used)


def same_but_one(was, now, more=1):
    a, b = inside(was), inside(now)
    chain = lambda x: [(q[3] == p[4]) for p, q in zip(x, x[1:])]
    flat = lambda x: [(q[0], q[1], q[2], q[5]) for q in x]
    zero = all(now[p - U(now, 0x104):p - U(now, 0x104) + 2] == b'\0\0' for i in range(U(now, 0x11C)) for p in struct.unpack_from('<2I', now, U(now, 0x120) - U(now, 0x104) + i * 56 + 28))
    good = a[0] == b[0] and flat(a[1]) == flat(b[1][:-more]) and chain(a[1]) == chain(b[1][:-more]) and b[1][-1][1] == b'trainer' and zero
    if not good or b[2] and not a[2] or b[3] > U(now, 0x108):
        print(a[0] == b[0], flat(a[1]) == flat(b[1][:-more]), chain(a[1]) == chain(b[1][:-more]), zero, b[2], hex(b[3]), hex(U(now, 0x108)))
        return False
    return True
