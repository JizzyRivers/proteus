#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""python3 tools/trainer.py    makes src/trainer_code.h out of tools/trainer.s, w clang and llvm-objcopy, llvm-nm"""
import os
import subprocess
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
with tempfile.TemporaryDirectory() as t:
    o, b = os.path.join(t, 'o.o'), os.path.join(t, 'b')
    subprocess.check_call(['clang', '--target=i386-elf', '-c', os.path.join(here, 'trainer.s'), '-o', o])
    subprocess.check_call(['llvm-objcopy', '-O', 'binary', '-j', '.text', o, b])
    names = {x.split()[2]: int(x.split()[0], 16) for x in subprocess.check_output(['llvm-nm', o], text=True).splitlines() if x.split()[1] in 'Tt'}
    data = open(b, 'rb').read()
want = ['smbus', 'patchit', 'hookit', 'hookigk', 'keys', 'clear', 'write', 'memory']
out = '/* made by tools/trainer.py out of tools/trainer.s */\n\nenum { ' + ', '.join('CODE_%s = %d' % (n.upper(), names[n]) for n in want) + ' };\n'
out += 'static const uint8_t trainer_code[%d] =\n{\n' % len(data)
for i in range(0, len(data), 16):
    out += '\t' + ', '.join('0x%02X' % x for x in data[i:i + 16]) + (',\n' if i + 16 < len(data) else '\n')
open(os.path.join(here, '..', 'src', 'trainer_code.h'), 'w', newline='\n').write(out + '};\n')
print(len(data), names)
