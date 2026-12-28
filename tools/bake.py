#!/usr/bin/env python3
"""Turns the fonts into src/letters.bin and src/letters.h: every letter at every
size and width the launcher uses, as pictures with 16 levels of see-through.

  python3 tools/bake.py FOLDER      needs Pillow

FOLDER has Archivo-VF.ttf and Rakkas-Regular.ttf, from github.com/google/fonts
(ofl/archivo, ofl/rakkas). Only needed to change sizes: the result is in here."""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ALL = ''.join(map(chr, range(32, 127)))
ARCHIVO, RAKKAS = 'Archivo-VF.ttf', 'Rakkas-Regular.ttf'
FACES = [  # name, font, size, (weight, width), letters. A row of the same kind goes from wide to narrow
    ('NAME', ARCHIVO, 24, (800, 92), ALL), ('NAME_2', ARCHIVO, 24, (800, 80), ALL),
    ('NAME_3', ARCHIVO, 24, (800, 70), ALL), ('NAME_4', ARCHIVO, 24, (800, 62), ALL),
    ('ROW', ARCHIVO, 21, (700, 92), ALL), ('ROW_2', ARCHIVO, 21, (700, 80), ALL),
    ('ROW_3', ARCHIVO, 21, (700, 70), ALL), ('ROW_4', ARCHIVO, 21, (700, 62), ALL),
    ('ACTION', ARCHIVO, 23, (700, 92), ALL), ('ACTION_2', ARCHIVO, 23, (700, 80), ALL),
    ('ACTION_3', ARCHIVO, 23, (700, 62), ALL),
    ('TEXT', ARCHIVO, 19, (700, 92), ALL), ('TEXT_2', ARCHIVO, 19, (700, 80), ALL),
    ('TEXT_3', ARCHIVO, 19, (700, 62), ALL),
    ('QUIET', ARCHIVO, 19, (600, 80), ALL), ('QUIET_2', ARCHIVO, 19, (600, 62), ALL),
    ('STATE', ARCHIVO, 18, (600, 80), ALL),
    ('KEY', ARCHIVO, 18, (800, 100), 'ABCEHIKLRSTWXYdhlo0123456789.'),
    ('TITLE', RAKKAS, 28, None, ALL), ('BIG', RAKKAS, 34, None, ALL),
    ('NUMBER', RAKKAS, 92, None, '0123456789%'),
    # the code to link with: the letters it can have
    ('CODE', ARCHIVO, 60, (800, 80), '23456789ABCDEFGHJKLMNPQRSTUVWXYZ'),
]


def main():
    fonts, out = Path(sys.argv[1]), Path(__file__).resolve().parent.parent / 'src'
    table, pixels, starts, count = b'', bytearray(), [], 0
    for name, file, size, axes, letters in FACES:
        font = ImageFont.truetype(str(fonts / file), size, layout_engine=ImageFont.Layout.BASIC)
        if axes:
            font.set_variation_by_axes(list(axes))
        starts.append((name, count))
        for letter in ALL:
            at, step, x, y, w, h = len(pixels), 0, 0, 0, 0, 0
            if letter in letters:
                step = round(font.getlength(letter) * 64)
                x, y, right, bottom = font.getbbox(letter, anchor='ls')
                w, h = max(0, right - x), max(0, bottom - y)
                picture = Image.new('L', (w + 1 & ~1, h))
                ImageDraw.Draw(picture).text((-x, -y), letter, font=font, fill=255, anchor='ls')
                levels = [(value * 15 + 127) // 255 for value in picture.tobytes()]
                pixels += bytes(a << 4 | b for a, b in zip(levels[::2], levels[1::2]))
            table += struct.pack('<IhbbBBxx', at, step, x, y, w, h)
            count += 1
    (out / 'letters.bin').write_bytes(table + pixels)
    lines = ['/* made by tools/bake.py. Archivo and Rakkas, SIL Open Font License: fonts/ */', 'enum', '{']
    lines += [f'\tFACE_{name} = {start},' for name, start in starts]
    lines += [f'\tLETTERS = {count}', '};', '']
    (out / 'letters.h').write_text('\n'.join(lines), newline='\n')
    print(count, 'letters', len(table) + len(pixels), 'bytes')


main()
