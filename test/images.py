# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""Makes small xbox disc images for the tests: .iso, .cci, whole or in parts."""

import ctypes
import struct

SECTOR = 2048


def lz4(data):
    """One lz4 block, from the system's library."""
    library = ctypes.CDLL('liblz4.so.1')
    out = ctypes.create_string_buffer(library.LZ4_compressBound(len(data)))
    size = library.LZ4_compress_default(bytes(data), out, len(data), len(out))
    return out.raw[:size]


def iso(files, start=0):
    """files: {'name': bytes, or a dict for a folder}. start: the sector the game begins at."""
    sectors = {32: b'', 33: b''}
    next_free = [40]

    def put(data):
        at = next_free[0]
        for i in range(0, len(data), SECTOR):
            sectors[at + i // SECTOR] = data[i:i + SECTOR]
        next_free[0] += max(1, (len(data) + SECTOR - 1) // SECTOR)
        return at

    def folder(files):
        if not files:
            return put(b'\xff' * SECTOR), SECTOR
        names = sorted(files, key=str.upper)
        entries = {}
        for name in names:
            is_folder = isinstance(files[name], dict)
            sector, size = folder(files[name]) if is_folder else (put(files[name]), len(files[name]))
            entries[name] = (sector, size, 0x10 if is_folder else 0x80)
        order = []                      # the middle one first, so it is a real tree

        def add(low, high):
            if low < high:
                middle = (low + high) // 2
                order.append(names[middle])
                add(low, middle)
                add(middle + 1, high)
        add(0, len(names))
        places, at = {}, 0
        for name in order:              # an entry never crosses into another sector
            length = (14 + len(name) + 3) // 4 * 4
            if at // SECTOR != (at + length - 1) // SECTOR:
                at = (at // SECTOR + 1) * SECTOR
            places[name] = at
            at += length
        table = bytearray(b'\xff' * ((at + SECTOR - 1) // SECTOR * SECTOR))

        def write(low, high):
            if low >= high:
                return 0
            middle = (low + high) // 2
            name = names[middle]
            struct.pack_into('<HHIIBB', table, places[name], write(low, middle), write(middle + 1, high),
                             *entries[name], len(name))
            table[places[name] + 14:places[name] + 14 + len(name)] = name.encode()
            return places[name] // 4
        write(0, len(names))
        return put(bytes(table)), len(table)

    root, size = folder(files)
    sectors[32] = (b'MICROSOFT*XBOX*MEDIA' + struct.pack('<II', root, size)).ljust(0x7EC, b'\0') \
        + b'MICROSOFT*XBOX*MEDIA'
    out = bytearray((start + next_free[0]) * SECTOR)
    for at, data in sectors.items():
        out[(start + at) * SECTOR:(start + at) * SECTOR + len(data)] = data
    return bytes(out)


def cci(data):
    blocks, index, at = [], [], 32
    for i in range(0, len(data), SECTOR):
        sector = data[i:i + SECTOR]
        small = lz4(sector)
        if len(small) < SECTOR - 8:
            pad = -(len(small) + 1) % 4
            block = bytes([pad]) + small + bytes(pad)
            index.append(at >> 2 | 0x80000000)
        else:
            block = sector
            index.append(at >> 2)
        blocks.append(block)
        at += len(block)
    index.append(at >> 2)
    return b'CCIM' + struct.pack('<IQQIBBH', 32, len(data), at, SECTOR, 1, 2, 0) + b''.join(blocks) \
        + struct.pack(f'<{len(index)}I', *index)


def unlz4(data):
    out, at = bytearray(), 0

    def count(first, at):
        while first >= 15:
            more = data[at]
            at += 1
            first += more
            if more != 255:
                break
        return first, at
    while at < len(data):
        token = data[at]
        plain, at = count(token >> 4, at + 1)
        out += data[at:at + plain]
        at += plain
        if at == len(data):
            break
        back = data[at] | data[at + 1] << 8
        length, at = count(token & 15, at + 2)
        assert 0 < back <= len(out)
        for _ in range(length + 4):
            out.append(out[-back])
    return bytes(out)


def sectors_of(part):
    """What is in one part, by libCCI's description and as strict as Cerbios: no stored sector is longer than 2048."""
    if part[:4] != b'CCIM':
        return part[:len(part) // SECTOR * SECTOR]
    size, index = struct.unpack_from('<QQ', part, 8)
    places = struct.unpack_from(f'<{size // SECTOR + 1}I', part, index)
    out = []
    assert (places[-1] & 0x7FFFFFFF) << 2 == index
    for here, after in zip(places, places[1:]):
        block = part[(here & 0x7FFFFFFF) << 2:(after & 0x7FFFFFFF) << 2]
        assert 0 < len(block) <= SECTOR
        if here >> 31:
            block = unlz4(block[1:len(block) - block[0]])
        assert len(block) == SECTOR
        out.append(block)
    return b''.join(out)


def files_of(pieces, start=0):
    """The other way around: {'name': bytes ...} of an image in parts."""
    data = b''.join(sectors_of(piece) for piece in pieces)[start * SECTOR:]

    def look_up(table, name):
        """The way the console does it: left or right at every name."""
        at = 0
        while True:
            left, right, _, _, _, length = struct.unpack_from('<HHIIBB', table, at * 4)
            assert at * 4 // SECTOR == (at * 4 + 13 + length) // SECTOR     # no entry in two sectors
            here = table[at * 4 + 14:at * 4 + 14 + length].decode()
            if here.upper() == name.upper():
                return here
            at = left if name.upper() < here.upper() else right
            assert at not in (0, 0xFFFF), name

    def folder(sector, size):
        table, found, todo = data[sector * SECTOR:sector * SECTOR + size], {}, [0] if size else []
        while todo:
            at = todo.pop() * 4
            left, right, where, length, kind, name = struct.unpack_from('<HHIIBB', table, at)
            if left == 0xFFFF:
                continue
            todo += [side for side in (left, right) if side]
            found[table[at + 14:at + 14 + name].decode()] = folder(where, length) if kind & 0x10 \
                else data[where * SECTOR:where * SECTOR + length]
        assert all(look_up(table, name) == name for name in found)
        return found
    assert data[32 * SECTOR:32 * SECTOR + 20] == b'MICROSOFT*XBOX*MEDIA'
    return folder(*struct.unpack_from('<II', data, 32 * SECTOR + 20))


def parts(data, *cuts):
    """Cut at these sectors."""
    ends = [0, *(cut * SECTOR for cut in cuts), len(data)]
    return [data[a:b] for a, b in zip(ends, ends[1:])]
