#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""build.sh test: gives the made-up game its own title id (everything made with
nxdk has the same one) and makes its patch."""

import shutil
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent.parent / 'tools'))
import make_patch  # noqa: E402

out = Path(sys.argv[1])
made = {}
for which in ('ORIGINAL', 'CUSTOM'):
    data = bytearray((out / f'{which}.xbe').read_bytes())
    struct.pack_into('<I', data, make_patch.certificate(data, which) + 8, 0x544C0001)
    made[which] = bytes(data)
game, recomp = out / 'testgame', out / 'recomps' / 'test'
game.mkdir(exist_ok=True)
recomp.mkdir(parents=True, exist_ok=True)
(game / 'default.xbe').write_bytes(made['ORIGINAL'])
shutil.copy(HERE / 'data.txt', game)
(recomp / 'test.rcp').write_bytes(make_patch.make(made['ORIGINAL'], made['CUSTOM']))
(recomp / 'recomp.ini').write_text(
    'name = Launcher Test Game\nplay = Custom version\nversion = 1\nfile = custom.xbe\npatch = test.rcp\n')
