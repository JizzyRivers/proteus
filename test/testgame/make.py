#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""build.sh test: makes two games out of the made-up one, a normal folder and a
.cci image in two parts, each with its own title id (everything made with nxdk
has the same one) and its patch."""

import random
import shutil
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent.parent / 'tools'), str(HERE.parent)]
import images  # noqa: E402
import make_patch  # noqa: E402


def titled(path, title):
    data = bytearray(path.read_bytes())
    struct.pack_into('<I', data, make_patch.certificate(data, path) + 8, title)
    return bytes(data)


out = Path(sys.argv[1])
data = (HERE / 'data.txt').read_bytes()
for title, name, folder in ((0x544C0001, 'Launcher Test Game', 'testgame'), (0x544C0002, 'Launcher Test Packed', 'packed')):
    original, custom = titled(out / 'ORIGINAL.xbe', title), titled(out / 'CUSTOM.xbe', title)
    game, recomp = out / 'games' / folder, out / 'recomps' / folder
    game.mkdir(parents=True, exist_ok=True)
    recomp.mkdir(parents=True, exist_ok=True)
    (game / 'default.xbe').write_bytes(original)
    if folder == 'packed':
        noise = random.Random(1).randbytes(12_000_000)
        disc = images.iso({'default.xbe': original, 'data.txt': b'hello from the unpacked image\n',
                           'big.bin': noise, 'levels': {f'{i}.txt': data * i for i in range(200)}})
        for part, piece in enumerate(images.parts(disc, 3000)):
            (game / f'packed.{part + 1}.cci').write_bytes(images.cci(piece))
    else:
        shutil.copy(HERE / 'data.txt', game)
    (recomp / 'test.rcp').write_bytes(make_patch.make(original, custom))
    (recomp / 'recomp.ini').write_text(
        f'name = {name}\nplay = Custom version\nversion = 1\nfile = custom.xbe\npatch = test.rcp\n')
