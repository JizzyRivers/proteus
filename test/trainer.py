#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""trainer.py PROGRAM(test/trainer.c) FOLDER [GAME.xbe TRAINER]    needs unicorn (pip). Puts trainers in xbes and
runs the start of them on a made-up cpu: does the trainer run, with what it needs, n does the game start after it"""
import hashlib
import struct
import subprocess
import sys

from made import *  # noqa: E402,F403
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INSN, UC_HOOK_CODE
from unicorn.x86_const import *

PROGRAM, FOLDER = sys.argv[1:3]
bad = tests = 0


def check(what, good):
    global bad, tests
    tests += 1
    if not good:
        bad += 1
        print('WRONG:', what)


def put(xbe, trainer, on, xbtf=False):
    a, b, c = FOLDER + '/in.xbe', FOLDER + ('/t.xbtf' if xbtf else '/t.etm'), FOLDER + '/out.xbe'
    open(a, 'wb').write(xbe); open(b, 'wb').write(trainer)
    said = subprocess.run([PROGRAM, a, b, on, c], capture_output=True, text=True).stdout.splitlines()
    return said, open(c, 'rb').read() if said[-1].startswith('ok') else None


def entry(d): return next(e for e in (U(d, 0x128) ^ k for k in (KEY, 0x94859D4B)) if 0 <= e - U(d, 0x104) < U(d, 0x10C))


class Machine:
    """loads it like the xbox does, n stops when the game's own start comes"""
    def __init__(s, d, start):
        s.d, s.outs = d, []
        base, headers, image = U(d, 0x104), U(d, 0x108), U(d, 0x10C)
        s.u = u = Uc(UC_ARCH_X86, UC_MODE_32)
        u.mem_map(base, (image + 0xFFF) & ~0xFFF)
        u.mem_map(0xD0000000, 0x10000)
        u.mem_write(base, d[:headers])
        n, table = U(d, 0x11C), U(d, 0x120) - base
        s.sections = [struct.unpack_from('<9I20s', d, table + i * 56) for i in range(n)]
        for q in s.sections:
            assert q[1] + q[2] <= base + image, 'a section past the end'
            if q[0] & 2:
                u.mem_write(q[1], d[q[3]:q[3] + min(q[4], q[2])])
        u.reg_write(UC_X86_REG_ESP, 0xD0008000)
        u.reg_write(UC_X86_REG_CR0, 0x10011)
        u.hook_add(UC_HOOK_INSN, lambda u, port, size, value, _: s.outs.append((port, value)), None, 1, 0, UC_X86_INS_OUT)
        s.start = start

    def boot(s):
        u = s.u
        for i, r in enumerate((UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_EBP)):
            u.reg_write(r, 0x1111 * (i + 1))
        try:
            u.emu_start(entry(s.d), s.start, timeout=20 * 1000000)
        except Exception as e:
            print(e, "at %X, stack" % u.reg_read(UC_X86_REG_EIP), bytes(u.mem_read(u.reg_read(UC_X86_REG_ESP), 32)).hex())
            return False
        return u.reg_read(UC_X86_REG_EIP) == s.start and u.reg_read(UC_X86_REG_ESP) == 0xD0008000 and u.reg_read(UC_X86_REG_CR0) == 0x10011 \
            and [u.reg_read(r) for r in (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_EBP)] == [0x1111 * (i + 1) for i in range(7)]

    def number(s, at): return U(s.u.mem_read(at, 4), 0)

    def call(s, at, words=(), stack=0xD0006000):
        s.u.mem_write(stack, P(0xD0000100) + b''.join(map(P, words)))
        s.u.reg_write(UC_X86_REG_ESP, stack)
        s.u.emu_start(at, 0xD0000100, timeout=20 * 1000000)
        return s.u.reg_read(UC_X86_REG_ESP) - stack


# if switch k is on: [11800 + 4 k] = 0x99 + k
def pokes(switches, _):
    code = b''
    for k in range(3):
        code += b'\x80\xBD' + P(switches + k) + b'\0' + b'\x74\x0A' + b'\xC7\x05' + P(0x11800 + 4 * k) + P(0x99 + k)
    return code + b'\xC3'


said, d = put(small_xbe(), etm(pokes, 3), '101')
check('read', said[0] == 'A Game|somebody|544C0001|00000000|00000000|cheat 0|cheat 1|cheat 2')
m = Machine(d, 0x11000)
check('the game starts after it, all as it was', m.boot())
check('the ones that are on', [m.number(0x11800 + 4 * k) for k in range(3)] == [0x99, 0, 0x9B])
q = m.sections[-1]
raw = d[q[3]:q[3] + q[4]]
check('its digest', q[9] == hashlib.sha1(P(len(raw)) + raw).digest())
check('the old sections', len(m.sections) == 3 and [x[:5] for x in m.sections[:2]] == [struct.unpack_from('<5I', small_xbe(), 0x300 + i * 56) for i in range(2)])
check('the name', bytes(m.u.mem_read(q[5], 8)) == b'trainer\0')
check('where the counters are', [m.number(a & ~3) & 0xFFFF for a in q[7:9]] == [0, 0] and q[7] != q[8])
check('the header', same_but_one(small_xbe(), d))
# the other key, of debug xbes
x = small_xbe(); x[0x128:0x12C] = P(0x11000 ^ 0x94859D4B)
x = put(x, etm(pokes, 3), '111')[1]
check('debug key', U(x, 0x128) ^ 0x94859D4B == U(d, 0x128) ^ KEY and Machine(x, 0x11000).boot())
# two of them
said, two = put(d, etm(lambda s, w: b'\xC7\x05' + P(0x11900) + P(7) + b'\xC3'), '1')
m = Machine(two, 0x11000)
check('two in one', m.boot() and m.number(0x11900) == 7 and m.number(0x11800) == 0x99 and len(m.sections) == 4)


# an .xbtf: asks for all six, hooks a function n the pad
def toys(switches, wants):
    call = lambda k, *w: b''.join(b'\x68' + P(x) for x in reversed(w)) + b'\xFF\x95' + P(wants + 4 * k)
    inside = b'\xB8' + P(0x1234) + b'\xC3'
    code = call(0, 8, 0xF0) + call(1, 0x11A00, 0xCAFE) + call(2, 0x11B00, 0xFFFF0000) + call(3, 0x11103) + call(4) + call(5, 1, 2) + b'\xC3'
    at = 0x1E + switches * 0 + code.index(P(0xFFFF0000))
    toys.fix = (code.index(P(0xFFFF0000)), len(code))
    return code + inside


plain = bytearray(etm(toys, 1, wants=1))
start = U(plain, 0x1A)
plain[start + toys.fix[0]:start + toys.fix[0] + 4] = P(start + toys.fix[1])
x = small_xbe()
# the game: 11100: push ecx?; push edx; push 5; call 11200. what it calls: eax = 77, ret 8
x[0x1100:0x1108] = b'\x52\x6A\x05\xE8' + P(0x11200 - 0x11108)
x[0x1108] = 0xC3
x[0x1200:0x1208] = b'\xB8' + P(77) + b'\xC2\x08\x00'[:3]
said, d = put(x, scramble(bytes(plain)), '1', True)
check('read an xbtf', said[0].startswith('A Game|somebody|544C0001') and d)
m = Machine(d, 0x11000)
check('it starts', m.boot())
check('smbus', m.outs == [(0xC004, 0x20), (0xC008, 8), (0xC006, 0xF0), (0xC006, 0xF0), (0xC002, 0x1A)])
check('patchit', m.number(0x11A00) == 0xCAFE)
check('hookit', m.call(0x11B00) == 4 and m.u.reg_read(UC_X86_REG_EAX) == 0x1234)


def pad(buttons):
    """one round of the game reading its pad"""
    m.u.mem_write(0xD0001000, bytes(0x40)); m.u.mem_write(0xD0001000 + 8 + 12, bytes([buttons]))
    for r in (UC_X86_REG_EDX,):
        m.u.reg_write(r, 0xD0001000)
    m.u.reg_write(UC_X86_REG_EBX, 0)
    return m.call(0x11100) == 4 and m.u.reg_read(UC_X86_REG_EAX) == 77 and m.u.reg_read(UC_X86_REG_EBX) == 0


flags = lambda: list(m.u.mem_read(0x10151, 13))
check('the pad still works', pad(0) and pad(0))
for i, b in enumerate((0x81, 0x82, 0x84, 0x88, 0x41, 0x42, 0x44, 0x48, 0xC0, 0x60, 0x50, 0xA0, 0x90)):
    before = flags()
    check('keys %d' % i, pad(b) and [a ^ c for a, c in zip(before, flags())] == [int(k == i) for k in range(13)])
    check('held %d' % i, pad(b) and sum(a ^ c for a, c in zip(before, flags())) == 1)
    pad(0)
pad(0x81)
check('off again', flags()[0] == 0)
for hs in (0xFE0, 0x1000):          # nothing behind it, or very little: in the logo
    x = small_xbe(); x[0x108:0x10C] = P(hs)
    r = put(x, etm(pokes, 3), '1')[1]
    check('in the logo', r and same_but_one(x, r) and Machine(r, 0x11000).boot() and U(r, 0x174) == 0)
    r2 = put(r, etm(pokes, 3), '1')
    check('no room for two', r2[1] is None or same_but_one(r, r2[1]))
x = small_xbe(logo=0); x[0x108:0x10C] = P(0x1000); x[0x170:0x178] = P(0) * 2
check('no room', put(x, etm(pokes, 3), '1')[0][-1] == 'no room')
x = small_xbe(); x[0x400:0x480] = b'\1' * 128
check('somebody else is behind it', (lambda r: r and same_but_one(x, r) and r[0x400:0x480] == b'\1' * 128)(put(x, etm(pokes, 3), '1')[1]))
good = etm(pokes, 3)
import random
rng, broken = random.Random(5), 0
for i in range(150):
    t = bytearray(good[:rng.randrange(4, len(good) + 1)])
    for _ in range(rng.randrange(1, 5)):
        t[rng.randrange(min(len(t), 0x40))] = rng.randrange(256)
    r = subprocess.run([PROGRAM, FOLDER + '/in.xbe', '/dev/null', '1', FOLDER + '/o'], capture_output=True) if 0 else put(small_xbe(), bytes(t), '111')
    broken += not r[0]
check('broken ones', not broken)
if len(sys.argv) == 4:            # the heads of real ones: {name: (size, first bytes)}
    import pickle
    ok = 0
    for name, (size, head) in pickle.load(open(sys.argv[3], 'rb')).items():
        r = put(head, etm(pokes, 3), '1')[1]
        ok += bool(r)
        if not r: print('no room:', name)
        else:
            check(name, same_but_one(head, r))
            two = put(r, etm(pokes, 3), '1')[1]
            if two: check(name + ' twice', same_but_one(r, two))
    print(ok, 'real ones have room')
if len(sys.argv) > 4:
    game, one = open(sys.argv[3], 'rb').read(), open(sys.argv[4], 'rb').read()
    said, d = put(game, one, '1111')
    print(said, 'title %08X' % U(game, U(game, 0x118) - U(game, 0x104) + 8))
    if d:
        own = entry(game)
        m = Machine(d, own); was = Machine(game, own)
        check('a real game', m.boot())
        n = U(game, 0x10C); a, b = m.u.mem_read(0x10000, n), was.u.mem_read(0x10000, n)
        print('it changed', [hex(0x10000 + i) for i in range(0x1000, n) if a[i] != b[i]][:20])
print(tests, 'tests,', bad, 'wrong')
sys.exit(bad != 0)
