#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""Makes the patch the launcher needs:

    make_patch.py <the game's own default.xbe> <ur custom .xbe> <out.rcp>

Every retail version (region) of the game needs its own. The patch has only
the bytes that differ, and it is tried here before it is written."""

import hashlib
import struct
import sys

JOIN = 8        # an edit costs 8 bytes, so closer ones than this become one
LONGEST = 64 * 1024 * 1024


def number(data, at):
    return struct.unpack_from('<I', data, at)[0]


def certificate(xbe, name):
    if xbe[:4] != b'XBEH':
        sys.exit(f'{name} is not an xbe')
    at = number(xbe, 0x118) - number(xbe, 0x104)
    if not 0x178 <= at <= len(xbe) - 0xA4:
        sys.exit(f'{name} has a strange header')
    return at


def masks_of(game):
    """What ripping tools change in a default.xbe, so it is no part of 'is this
    the right game': the signature, the allowed media and the region."""
    at = certificate(game, 'the game')
    return [(4, 0x100), (at + 0x9C, 8)]


def masked(game, masks):
    game = bytearray(game)
    for at, length in masks:
        game[at:at + length] = bytes(length)
    return bytes(game)


def edits_between(game, result, masks):
    base = game[:len(result)].ljust(len(result), b'\0')
    # the masked bytes always come from the patch: the player's may differ
    always = bytearray(len(result))
    for at, length in masks:
        always[at:at + length] = b'\1' * length
    spans = []
    for at in range(0, len(result), 4096):
        if result[at:at + 4096] == base[at:at + 4096] and not any(always[at:at + 4096]):
            continue
        for i in range(at, min(at + 4096, len(result))):
            if result[i] != base[i] or always[i]:
                if spans and i - spans[-1][1] <= JOIN:
                    spans[-1][1] = i + 1
                else:
                    spans.append([i, i + 1])
    return [(start, result[start:end]) for start, end in spans]


def make(game, result):
    masks = masks_of(game)
    certificate(result, 'the custom xbe')
    if max(len(game), len(result)) > LONGEST:
        sys.exit('too big for the launcher')
    if any(at + length > len(result) for at, length in masks):
        sys.exit('the custom xbe is too small')
    edits = edits_between(game, result, masks)
    title = number(game, certificate(game, 'the game') + 8)
    out = b'RCP1' + struct.pack('<I', len(game)) + hashlib.sha256(masked(game, masks)).digest()
    out += struct.pack('<I', len(result)) + hashlib.sha256(result).digest()
    out += struct.pack('<III', title, len(masks), len(edits))
    out += b''.join(struct.pack('<II', *one) for one in masks)
    return out + b''.join(struct.pack('<II', at, len(data)) + data for at, data in edits)


def apply(patch, game):
    """The same thing the launcher does, for checking."""
    assert patch[:4] == b'RCP1'
    masks_count, edits = struct.unpack_from('<II', patch, 80)
    masks = [struct.unpack_from('<II', patch, 88 + 8 * i) for i in range(masks_count)]
    size = number(patch, 40)
    assert number(patch, 4) == len(game)
    assert hashlib.sha256(masked(game, masks)).digest() == patch[8:40], 'not the game it is for'
    out = bytearray(game[:size].ljust(size, b'\0'))
    at = 88 + 8 * masks_count
    for _ in range(edits):
        where, length = struct.unpack_from('<II', patch, at)
        out[where:where + length] = patch[at + 8:at + 8 + length]
        at += 8 + length
    assert at == len(patch)
    assert hashlib.sha256(out).digest() == patch[44:76]
    return bytes(out)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    with open(sys.argv[1], 'rb') as file:
        game = file.read()
    with open(sys.argv[2], 'rb') as file:
        result = file.read()
    patch = make(game, result)
    if apply(patch, game) != result:
        sys.exit('the patch does not give the same xbe back (a bug in make_patch)')
    with open(sys.argv[3], 'wb') as file:
        file.write(patch)
    print(f'{sys.argv[3]}: {len(patch):,} bytes, {number(patch, 84):,} edits, '
          f'title {number(patch, 76):08X}, game {len(game):,} -> {len(result):,} bytes')


if __name__ == '__main__':
    main()
