#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""python3 test/test.py    needs linux n gcc. The launcher's own code, on made-up xbes."""

import hashlib
import io
import itertools
import json
import os
import random
import re
import shutil
import ssl
import struct
import subprocess
import threading
import sys
import tempfile
import unittest
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from urllib.parse import quote

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / 'tools'), str(HERE)]
import images  # noqa: E402
import make_patch  # noqa: E402
import made  # noqa: E402

TITLE = 0x544C0001
CERTIFICATE = 0x200


def xbe(size, seed, title=TITLE):
    data = bytearray(random.Random(seed).randbytes(size))
    data[:4] = b'XBEH'
    struct.pack_into('<I', data, 0x104, 0x10000)
    struct.pack_into('<I', data, 0x118, 0x10000 + CERTIFICATE)
    struct.pack_into('<I', data, CERTIFICATE + 8, title)
    return data


def custom_of(game, extra=70000):
    """Like a recomp: jumps here and there, and a section on the end."""
    rng = random.Random(9)
    out = bytearray(game)
    for at in [65534, 131071, len(game) - 5] + [rng.randrange(0x400, len(game) - 5) for _ in range(300)]:
        out[at:at + 5] = rng.randbytes(5)
    return out + rng.randbytes(extra)


def xdelta(old, new, sums=True, window=100_000):
    """like xdelta3 -S none: what is the same in the same place is copied, the rest is in it"""
    def number(value):
        out = [value & 127]
        while value := value >> 7:
            out.insert(0, value & 127 | 128)
        return bytes(out)
    out = b'\xd6\xc3\xc4\0\0'
    for start in range(0, len(new), window):
        piece = new[start:start + window]
        data, code, places, at = b'', b'', b'', 0
        while at < len(piece):
            end = at
            alike = start + at < len(old) and old[start + at] == piece[at]
            while end < len(piece) and (start + end < len(old) and old[start + end] == piece[end]) == alike:
                end += 1
            code += (b'\x13' if alike else b'\1') + number(end - at)
            if alike:
                places += number(start + at)
            else:
                data += piece[at:end]
            at = end
        rest = (number(len(piece)) + b'\0' + number(len(data)) + number(len(code)) + number(len(places))
                + (struct.pack('>I', zlib.adler32(piece)) if sums else b'') + data + code + places)
        out += (b'\5' if sums else b'\1') + number(len(old)) + b'\0' + number(len(rest)) + rest
    return out


class Launcher(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'cli'
        subprocess.run(['gcc', '-std=c99', '-D_DEFAULT_SOURCE', '-g', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-Wno-format-truncation', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-o', cls.cli, HERE / 'cli.c', HERE / 'files_posix.c',
                        HERE / '../src/recomp.c', HERE / '../src/image.c', HERE / '../src/patches.c', HERE / '../src/unzip.c', HERE / '../src/vcdiff.c', HERE / '../src/extras.c', HERE / '../src/newest.c', HERE / '../src/update.c',
                        HERE / '../src/trainer.c', HERE / '../src/sha256.c'], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.drive = self.root / 'drive'
        self.recomps = self.root / 'recomps'
        self.game = xbe(300_000, 1)
        self.custom = custom_of(self.game)
        self.folder = self.drive / 'Games' / 'A Game'
        self.put_game(self.folder, self.game)
        self.put_recomp([make_patch.make(self.game, self.custom)])

    def put_game(self, folder, data):
        folder.mkdir(parents=True, exist_ok=True)
        (folder / 'default.xbe').write_bytes(data)

    def put_recomp(self, patches, name='test', **changes):
        folder = self.recomps / name
        folder.mkdir(parents=True, exist_ok=True)
        ini = {'name': 'A Game', 'play': 'Online co-op', 'version': '1', 'file': 'online.xbe', **changes}
        lines = ['; a comment'] + [f'{key} = {value}' for key, value in ini.items()]
        for index, patch in enumerate(patches):
            (folder / f'{index}.rcp').write_bytes(patch)
            lines.append(f'patch = {index}.rcp')
        (folder / 'recomp.ini').write_text('\r\n'.join(lines))

    def newest(self, answer, version, name='TimeSplitters DX'):
        done = subprocess.run([self.cli, 'newest', answer, name, version], capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.strip()

    def test_newest(self):
        answer = 'Proteus\t0.10\nTimeSplitters DX\t11\tmore\nTimeSplitters DX 2\t99\r\nOther\t1.0\r\n'
        for name, mine, found in (
                ('TimeSplitters DX', '10', '1 11'), ('TimeSplitters DX', '9', '1 11'), ('TimeSplitters DX', '11', '0'),
                ('TimeSplitters DX', '12', '0'), ('TimeSplitters DX', '11.0', '0'), ('TimeSplitters DX', '10.9', '1 11'),
                ('TimeSplitters DX', '3b', '0'), ('TimeSplitters DX', '', '0'), ('TimeSplitters', '1', '0'), ('', '1', '0'),
                ('Proteus', '0.9', '1 0.10'), ('Proteus', '0.10', '0'), ('Proteus', '1', '0'), ('Other', '0.9.9', '1 1.0'),
                ('TimeSplitters DX 2', '98', '1 99'), ('Nobody', '1', '0')):
            with self.subTest(name=name, mine=mine):
                self.assertEqual(self.newest(answer, mine, name), found)

    def test_newest_nonsense(self):
        for text in ('', '\n', 'TimeSplitters DX', 'TimeSplitters DX\t', 'TimeSplitters DX\t\n', 'TimeSplitters DX\t11',
                     'TimeSplitters DX\t11x\n', 'TimeSplitters DX\t11.\n', 'TimeSplitters DX\t.11\n',
                     'TimeSplitters DX\t1..1\n', 'TimeSplitters DX\t-11\n', 'TimeSplitters DX\t%s%n\n',
                     'TimeSplitters DX\t1234567\n', 'TimeSplitters DX\t' + '1.' * 40 + '1\n',
                     '<html>TimeSplitters DX\t11\n', 'TimeSplitters DX 11\n'):
            with self.subTest(text=text):
                self.assertEqual(self.newest(text, '1'), '0')

    def test_lines(self):
        ini = self.recomps / 'test' / 'recomp.ini'
        ini.write_text(ini.read_text() + '\nfeature =\n' + ''.join(f'feature = f{i} = {i}\n' for i in range(9))
                       + 'next = ' + 'n' * 90 + '\n' + 'next = soon\n' * 5)
        self.assertEqual(self.run_cli(RECOMP_LINES='1'), ['recomps 1 bad 0'] + [f'feature f{i} = {i}' for i in range(6)]
                         + ['next ' + 'n' * 47] + ['next soon'] * 3 + [f'retail|A Game|0|{self.folder}'])

    def run_cli(self, *words, **env):
        done = subprocess.run([self.cli, self.recomps, self.drive, *words], capture_output=True, text=True,
                              env={**os.environ, **env})
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.splitlines()

    def files(self):
        return sorted(one.name for one in self.folder.iterdir())

    def test_find_build_check_remove(self):
        self.assertEqual(self.run_cli(), ['recomps 1 bad 0', f'retail|A Game|0|{self.folder}'])
        self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
        self.assertEqual((self.folder / 'online.xbe').read_bytes(), self.custom)
        self.assertEqual((self.folder / 'default.xbe').read_bytes(), self.game)
        self.assertEqual(self.files(), ['default.xbe', 'online.xbe'])
        self.assertEqual(self.run_cli('remove')[1:], [f'ready|A Game|0|{self.folder}', 'remove 1 retail'])
        self.assertEqual(self.files(), ['default.xbe'])

    def content(self, name):
        return (self.folder / name).read_bytes()

    def test_switch_and_back(self):
        self.run_cli('build')
        self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
        self.assertEqual(self.files(), ['default-original.txt', 'default-original.xbe', 'default.xbe'])
        self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')), (self.custom, self.game))
        self.assertEqual(self.run_cli('on')[1:], [f'ready|A Game|0|{self.folder}', 'on 0 ready on'])
        self.assertEqual(self.run_cli('off')[2], 'off 0 ready')
        self.assertEqual(self.files(), ['default.xbe', 'online.xbe'])
        self.assertEqual((self.content('default.xbe'), self.content('online.xbe')), (self.game, self.custom))
        self.assertEqual(self.run_cli('off')[2], 'off 0 ready')

    def test_remove_while_switched(self):
        self.run_cli('build')
        self.run_cli('on')
        self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
        self.assertEqual(self.files(), ['default.xbe'])
        self.assertEqual(self.content('default.xbe'), self.game)

    def test_update_while_switched(self):
        self.run_cli('build')
        self.run_cli('on')
        newer = custom_of(self.game, 5000)
        self.put_recomp([make_patch.make(self.game, newer)])
        self.assertEqual(self.run_cli('build', RECOMP_FULL='200000')[1:],
                         [f'old|A Game|0|{self.folder}', 'build 2 old'])
        self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')), (self.custom, self.game))
        self.assertEqual(self.run_cli('build')[1:], [f'old|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')), (newer, self.game))
        self.assertEqual(self.files(), ['default-original.txt', 'default-original.xbe', 'default.xbe'])

    def test_a_power_cut_while_updating_a_switched_one(self):
        for cut in (1, 2):
            with self.subTest(cut=cut):
                self.run_cli('build')
                self.run_cli('on')
                newer = custom_of(self.game, 5000 + cut)
                self.put_recomp([make_patch.make(self.game, newer)])
                self.run_cli('build', RECOMP_CUT=str(cut))
                self.assertIn(self.run_cli('build')[2], ('build 0 ready', 'build 0 ready on'))
                self.assertIn(self.game, (self.content('default.xbe'), (self.content('default-original.xbe')
                              if (self.folder / 'default-original.xbe').exists() else b'')))
                self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
                self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')),
                                 (newer, self.game))

    def test_a_power_cut_while_switching(self):
        self.run_cli('build')
        for how in ('on', 'off'):
            for cut in (1, 2):
                with self.subTest(how=how, cut=cut):
                    self.run_cli('off' if how == 'on' else 'on')
                    self.run_cli(how, RECOMP_CUT=str(cut))
                    lines = self.run_cli()
                    self.assertEqual(lines[1:], [f'ready|A Game|0|{self.folder}'])
                    kept = 'default.xbe' if (self.folder / 'online.xbe').exists() else 'default-original.xbe'
                    self.assertEqual(self.content(kept), self.game)
                    self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
                    self.assertEqual(self.content('default-original.xbe'), self.game)

    def test_the_game_copied_over_a_switched_one(self):
        self.run_cli('build')
        self.run_cli('on')
        self.put_game(self.folder, self.game)
        self.assertEqual(self.run_cli('build')[1:], [f'retail|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
        self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')), (self.custom, self.game))

    def test_never_over_somebody_elses_files(self):
        self.run_cli('build')
        (self.folder / 'default-original.xbe').write_bytes(b'mine')
        for note in (None, b'', b'online.xbe', b'../x.xbe ' + b'0' * 64, b'online.xbe ' + b'0' * 64, b'x' * 3000):
            with self.subTest(note=note):
                if note is not None:
                    (self.folder / 'default-original.txt').write_bytes(note)
                self.assertEqual(self.run_cli('on')[2], 'on 7 ready')
                self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')), (self.game, b'mine'))
                self.assertEqual(self.run_cli('off')[2], 'off 0 ready')
                self.assertEqual(self.content('default.xbe'), self.game)

    def test_a_full_drive_while_switching(self):
        self.run_cli('build')
        for full in ('0', '10', '200'):
            self.assertEqual(self.run_cli('on', RECOMP_FULL=full)[2], 'on 2 ready')
            self.assertEqual(self.files(), ['default.xbe', 'online.xbe'])
            self.assertEqual((self.content('default.xbe'), self.content('online.xbe')), (self.game, self.custom))
        self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
        # and back needs no room
        self.assertEqual(self.run_cli('off', RECOMP_FULL='0')[2], 'off 0 ready')
        self.assertEqual(self.content('default.xbe'), self.game)

    def test_setting_up_twice(self):
        for _ in range(2):
            self.assertEqual(self.run_cli('build')[2].split()[1], '0')
            self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
            self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')),
                             (self.custom, self.game))
        self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
        self.assertEqual({name: self.content(name) for name in self.files()}, {'default.xbe': self.game})

    def test_over_an_older_one_from_before_switching(self):
        (self.folder / 'online.xbe').write_bytes(custom_of(self.game, 7000))
        self.assertEqual(self.run_cli('build')[1:], [f'old|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
        self.assertEqual((self.content('default.xbe'), self.content('default-original.xbe')), (self.custom, self.game))

    def test_a_custom_version_is_never_taken_for_the_original(self):
        whole = xbe(150_000, 5)
        for kind in ('patch', 'whole'):
            for lost in (['default-original.txt'], ['default-original.xbe'],
                         ['default-original.txt', 'default-original.xbe']):
                with self.subTest(kind=kind, lost=lost):
                    for name in self.files():
                        (self.folder / name).unlink()
                    self.put_game(self.folder, self.game)
                    if kind == 'whole':
                        self.put_whole(whole)
                    self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
                    self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
                    for name in lost:
                        (self.folder / name).unlink()
                    before = {name: self.content(name) for name in self.files()}
                    for command in ('build', 'on', 'off', 'remove'):
                        self.run_cli(command)
                        self.assertEqual({name: self.content(name) for name in self.files()}, before)

    def test_two_recomps_of_one_game(self):
        second = custom_of(self.game, 9000)
        self.put_recomp([make_patch.make(self.game, second)], 'zwei', file='zwei.xbe')
        self.run_cli('build')
        lines = self.run_cli('on')
        self.assertEqual(sum(line == 'on 0 ready on' for line in lines), 2)
        self.assertEqual(self.content('default-original.xbe'), self.game)
        self.assertEqual(sum(line.startswith('ready|') for line in self.run_cli()), 2)
        self.assertEqual(sum(line == 'off 0 ready' for line in self.run_cli('off')), 2)
        self.assertEqual({name: self.content(name) for name in self.files()},
                         {'default.xbe': self.game, 'online.xbe': self.custom, 'zwei.xbe': second})

    def test_sizes_around_the_chunk(self):
        for size in (65535, 65536, 65537, 131072):
            for extra in (0, 1, 65536):
                with self.subTest(size=size, extra=extra):
                    game = xbe(size, size)
                    custom = bytearray(game) + bytes(range(1, 256)) * 257
                    custom = custom[:size + extra]
                    custom[size - 1] ^= 1
                    self.put_game(self.folder, game)
                    self.put_recomp([make_patch.make(game, custom)])
                    self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
                    self.assertEqual((self.folder / 'online.xbe').read_bytes(), custom)

    def test_custom_smaller_than_the_game(self):
        custom = custom_of(self.game)[:200_000]
        self.put_recomp([make_patch.make(self.game, custom)])
        self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
        self.assertEqual((self.folder / 'online.xbe').read_bytes(), custom)

    def test_a_rip_with_changed_media_region_and_signature_works(self):
        rip = bytearray(self.game)
        rip[4:0x104] = bytes(0x100)
        rip[CERTIFICATE + 0x9C:CERTIFICATE + 0xA4] = b'\xff' * 8
        self.put_game(self.folder, rip)
        self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
        self.assertEqual((self.folder / 'online.xbe').read_bytes(), self.custom)

    def test_another_version_of_the_game_is_left_alone(self):
        for change in (lambda data: data[:-1], lambda data: data[:-1] + bytes([data[-1] ^ 1])):
            self.put_game(self.folder, change(bytes(self.game)))
            self.assertEqual(self.run_cli('build')[1:], [f'unknown|A Game|-1|{self.folder}', 'build 3 unknown'])
            self.assertEqual(self.files(), ['default.xbe'])

    def test_the_patch_for_its_region(self):
        europe = xbe(310_000, 2)
        custom = custom_of(europe)
        self.put_recomp([make_patch.make(self.game, self.custom), make_patch.make(europe, custom)])
        self.put_game(self.drive / 'europe', europe)
        lines = self.run_cli('build')
        self.assertIn(f'retail|A Game|1|{self.drive}/europe', lines)
        self.assertIn(f'retail|A Game|0|{self.folder}', lines)
        self.assertEqual((self.drive / 'europe' / 'online.xbe').read_bytes(), custom)
        self.assertEqual((self.folder / 'online.xbe').read_bytes(), self.custom)

    def test_a_new_version_replaces_the_old_one(self):
        self.run_cli('build')
        newer = custom_of(self.game, 5000)
        self.put_recomp([make_patch.make(self.game, newer)])
        self.assertEqual(self.run_cli('build')[1:], [f'old|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual((self.folder / 'online.xbe').read_bytes(), newer)
        self.assertEqual(self.files(), ['default.xbe', 'online.xbe'])

    def test_a_full_drive_keeps_the_old_one(self):
        self.run_cli('build')
        old = (self.folder / 'online.xbe').read_bytes()
        self.put_recomp([make_patch.make(self.game, custom_of(self.game, 5000))])
        self.assertEqual(self.run_cli('build', RECOMP_FULL='200000')[2], 'build 2 old')
        self.assertEqual((self.folder / 'online.xbe').read_bytes(), old)
        self.assertEqual(self.files(), ['default.xbe', 'online.xbe'])

    def test_a_half_written_one_from_a_power_cut_is_replaced(self):
        (self.folder / 'online.xbe.new').write_bytes(b'half')
        self.assertEqual(self.run_cli('build')[1:], [f'retail|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual(self.files(), ['default.xbe', 'online.xbe'])

    def test_broken_patches_make_nothing(self):
        good = make_patch.make(self.game, self.custom)
        rng = random.Random(4)
        broken = [good[:-1], good[:200], good[:88]]
        for _ in range(60):
            at = rng.choice([rng.randrange(80, 700), rng.randrange(len(good))])
            broken.append(good[:at] + bytes([good[at] ^ 1 << rng.randrange(8)]) + good[at + 1:])
        for patch in broken:
            self.put_recomp([patch])
            for line in self.run_cli('build')[2:]:
                self.assertRegex(line, 'build [34] (unknown|retail)')
            self.assertEqual(self.files(), ['default.xbe'])
        self.assertEqual((self.folder / 'default.xbe').read_bytes(), self.game)

    def test_bad_recomps_are_left_out(self):
        good = make_patch.make(self.game, self.custom)
        for name in ('default.xbe', 'DEFAULT.XBE', 'default-original.xbe', '../online.xbe', '..\\online.xbe', 'online', 'a' * 40 + '.xbe', ''):
            self.put_recomp([good], file=name)
            self.assertEqual(self.run_cli(), ['recomps 0 bad 1'], name)
        self.put_recomp([good, b'RCP1'])
        self.assertEqual(self.run_cli(), ['recomps 0 bad 1'])
        self.put_recomp([good])
        self.put_recomp([], 'none')
        (self.recomps / 'empty').mkdir()
        self.assertEqual(self.run_cli()[0], 'recomps 1 bad 2')

    def test_only_looks_where_games_are(self):
        self.put_game(self.drive / 'UDATA' / 'x', self.game)
        self.put_game(self.drive / 'Other', xbe(5000, 3, 0x11111111))
        self.put_game(self.drive / 'Other' / 'inside', self.game)
        self.put_game(self.drive / 'not an xbe', b'hello')
        self.put_game(self.drive / 'a' / 'b' / 'c' / 'too deep', self.game)
        self.assertEqual(self.run_cli()[1:], [f'retail|A Game|0|{self.folder}'])

    def test_a_dashboard_on_the_drive_itself(self):
        """E:\\default.xbe is there on many consoles: the games next to it still are games"""
        (self.drive / 'default.xbe').write_bytes(xbe(50_000, 7, 0x0FACFAC0))
        self.assertIn('A Game', ' '.join(self.run_cli()))
        self.two_patches()
        self.assertIn('|A Game|', ' '.join(self.patches()))

    def test_no_drive(self):
        self.drive = self.root / 'nowhere'
        self.assertEqual(self.run_cli(), ['recomps 1 bad 0'])

    def test_patch_has_little_of_the_game(self):
        patch = make_patch.make(self.game, self.custom)
        self.assertLess(len(patch), 70000 + 303 * 13 + 600)
        self.assertEqual(hashlib.sha256(make_patch.apply(patch, bytes(self.game))).digest(), patch[44:76])

    # ---------- complete xbes, for recomps that only need the game's files

    def put_whole(self, data, digest=None, **changes):
        self.put_recomp([], xbe='whole.xbe', title=f'{TITLE:08X}', file='recomp.xbe',
                        sha256=digest or hashlib.sha256(data).hexdigest(), **changes)
        (self.recomps / 'test' / 'whole.xbe').write_bytes(data)

    def test_a_complete_xbe_goes_with_any_version(self):
        whole = bytes(xbe(200_000, 21, 0x11111111))
        self.put_whole(whole)
        self.put_game(self.folder, xbe(123_456, 22))
        self.assertEqual(self.run_cli('build')[1:], [f'retail|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual((self.folder / 'recomp.xbe').read_bytes(), whole)
        newer = bytes(xbe(210_000, 23, 0x11111111))
        self.put_whole(newer)
        self.assertEqual(self.run_cli('build')[1:], [f'old|A Game|0|{self.folder}', 'build 0 ready'])
        self.assertEqual((self.folder / 'recomp.xbe').read_bytes(), newer)
        self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
        self.assertEqual(self.files(), ['default.xbe'])

    def test_a_complete_xbe_and_a_packed_game(self):
        self.put_whole(b'recomp' * 50000)
        self.pack()
        self.assertIn('unpack 0 retail', self.unpack()[2])
        self.assertIn('build 0 ready', self.run_cli('build'))

    def test_a_bad_complete_xbe(self):
        whole = bytes(xbe(200_000, 21))
        self.put_whole(whole, hashlib.sha256(b'other').hexdigest())
        self.assertEqual(self.run_cli('build')[2], 'build 4 retail')
        self.put_whole(whole)
        self.assertEqual(self.run_cli('build', RECOMP_FULL='100000')[2], 'build 2 retail')
        self.assertEqual(self.files(), ['default.xbe'])
        for digest in ('12', 'g' * 64, '0' * 65):
            self.put_whole(whole, digest)
            self.assertEqual(self.run_cli(), ['recomps 0 bad 1'])
        self.put_whole(b'')
        self.assertEqual(self.run_cli(), ['recomps 0 bad 1'])
        self.put_whole(whole)
        (self.recomps / 'test' / 'whole.xbe').unlink()
        self.assertEqual(self.run_cli(), ['recomps 0 bad 1'])
        self.put_recomp([make_patch.make(self.game, self.custom)], xbe='whole.xbe', title=f'{TITLE:08X}', sha256='0' * 64)
        self.assertEqual(self.run_cli(), ['recomps 0 bad 1'])

    # ---------- patches from other people

    @staticmethod
    def jmp(parts, crc=None, kind='720p', name='A Game', author='somebody', notes='a note', title=TITLE):
        """parts: (what it says, line, line ...)"""
        version = f'{title:08X} (XX-001)' + (f' {{{crc:08X}}}' if crc is not None else '')
        lines = ["#Jay's Magic Patcher", 'system=Xbox', f'game-title={name}', 'region=NTSC', f'version={version}',
                 f'author={author}', f'notes={notes}']
        for label, *more in parts:
            lines += ['#' + label, *more]
        return f'{name} {{{kind}}} (NTSC) [{author}].jmp', '\r\n'.join(lines).encode()

    def swap(self, at, length, seed=1):
        """a search and replace of what is in the game there"""
        new = random.Random(seed).randbytes(length)
        self.patched[at:at + length] = new
        return self.game[at:at + length].hex().upper(), new.hex().upper()

    def put_patches(self, *patches, packed=True):
        folder = self.root / 'patches'
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir()
        if packed:
            with zipfile.ZipFile(folder / 'some.zip', 'w') as out:
                for index, (name, data) in enumerate(patches):
                    out.writestr(f'top/All/{name}', data, (zipfile.ZIP_DEFLATED, zipfile.ZIP_STORED)[index % 2])
        else:
            for name, data in patches:
                (folder / name).write_bytes(data)

    def patches(self, *words, **env):
        done = subprocess.run([self.cli, 'patches', self.root / 'patches', self.drive, *words], capture_output=True,
                              text=True, env={**os.environ, **env})
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.splitlines()

    def two_patches(self):
        """one by looking for bytes, one for just this version"""
        self.patched = bytearray(self.game)
        first = self.jmp([('one', *self.swap(5000, 12)), ('two', *self.swap(70000, 9, 2))], kind='Widescreen')
        self.patched[90000:90004] = b'\1\2\3\4'
        self.patched += b'the end'
        second = self.jmp([('at', '15F90:01020304'), ('end', 'APPEND:' + b'the end'.hex())], zlib.crc32(self.game))
        self.put_patches(first, second)

    def test_patches_in_a_folder(self):
        self.two_patches()
        before = self.tree(self.folder)
        self.assertEqual(self.patches()[0], 'patches 2')
        lines = self.patches('0')
        self.assertIn('rows 2 other 0 unsure 0 state 1 on 0 changed 0', lines[2])
        self.assertEqual(lines[3:], ['[ ] 720p|somebody|a note', '[ ] Widescreen|somebody|a note'])
        lines = self.patches('0', '11')
        self.assertIn('after 0', lines[5])
        self.assertEqual(self.content('default.xbe'), self.patched)
        self.assertEqual(self.content('default-original.xbe'), self.game)
        self.assertEqual(self.files(), ['default-original.txt', 'default-original.xbe', 'default.xbe', 'proteus-patches.txt'])
        lines = self.patches('0', '01')         # it knows what is on, and starts from the player's own one
        self.assertIn('state 3 on 1 changed 0', lines[2])
        self.assertEqual(lines[3:5], ['[x] 720p|somebody|a note', '[x] Widescreen|somebody|a note'])
        only = bytearray(self.patched[:len(self.game)])
        only[90000:90004] = self.game[90000:90004]
        self.assertEqual(self.content('default.xbe'), only)
        self.patches('0', '00')
        self.assertEqual(self.tree(self.folder), before)

    def test_patches_in_an_image(self):
        for way in (dict(), dict(kind='iso'), dict(cuts=(41, 200))):
            with self.subTest(**way):
                self.pack(**way)
                self.two_patches()
                before = self.tree(self.folder)
                self.assertIn('after 0', self.patches('0', '11')[5])
                self.assertInside(self.patched)
                self.assertIn('state 3 on 1 changed 0', self.patches('0')[2])
                self.patches('0', '00')
                after = self.tree(self.folder)
                self.assertEqual({name: data[:len(before[name])] for name, data in after.items()}, before)

    def test_patches_and_a_recomp_of_one_game(self):
        """the last one put in is the one that starts, and the player's own one is never lost"""
        for packed in (False, True):
            with self.subTest(packed=packed):
                if packed:
                    self.pack()
                self.two_patches()
                self.run_cli('build')
                self.run_cli('on')
                self.assertIn('after 0', self.patches('0', '11')[5])
                self.assertInside(self.patched) if packed else self.assertEqual(self.content('default.xbe'), self.patched)
                self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
                self.run_cli('on')
                self.assertInside(self.custom) if packed else self.assertEqual(self.content('default.xbe'), self.custom)
                self.assertRegex(self.patches('0')[2], 'changed 1')
                self.patches('0', '00')
                self.run_cli('remove')
                if packed:
                    self.assertInside(self.game)
                else:
                    self.assertEqual(self.files(), ['default.xbe'])
                    self.assertEqual(self.content('default.xbe'), self.game)

    # ---------- patches and a recomp together

    def both(self):
        """a recomp, and patches that touch other places of the game than it does"""
        self.two_patches()
        name, data = self.jmp([('at', '15F90:01020304')], zlib.crc32(self.game))
        wide = self.jmp([('one', *self.swap(5000, 12)), ('two', *self.swap(70000, 9, 2))], kind='Widescreen')
        self.put_patches((name, data), wide)
        self.env = {'PATCHES_RECOMPS': str(self.recomps), 'PATCHES_FOLDER': str(self.root / 'patches')}
        for at, length in ((5000, 12), (70000, 9), (90000, 4)):
            self.custom[at:at + length] = self.game[at:at + length]
        self.put_recomp([make_patch.make(self.game, self.custom)])
        self.together = bytearray(self.custom)
        for at, length in ((5000, 12), (70000, 9), (90000, 4)):
            self.together[at:at + length] = self.patched[at:at + length]

    def assertUsed(self, data, packed):
        if packed:
            self.assertInside(data)
        else:
            self.assertEqual(self.content('default.xbe'), data)

    def test_together_in_either_order(self):
        for packed in (False, True):
            with self.subTest(packed=packed):
                if packed:
                    self.pack()
                self.both()
                before = self.tree(self.folder)
                # the recomp first
                self.run_cli('build', **self.env)
                self.assertEqual(self.run_cli('on', **self.env)[2], 'on 0 ready on')
                lines = self.patches('0', **self.env)
                self.assertRegex(lines[2], 'rows 3 .* changed 0')
                self.assertEqual(lines[3], '[x] Online co-op||ur patches go on top of it')
                self.assertIn('after 0', self.patches('0', '-11', **self.env)[6])
                self.assertUsed(self.together, packed)
                self.assertEqual(self.run_cli('on', **self.env)[2], 'on 0 ready on both')
                self.assertRegex(self.patches('0', **self.env)[2], 'state 3 on 1 changed 0')
                # the recomp out, the patches stay
                self.assertEqual(self.run_cli('remove', **self.env)[2], 'remove 1 retail')
                alone = bytearray(self.patched[:len(self.game)])
                self.assertUsed(alone, packed)
                # and in again, now it is the last
                self.assertEqual(self.run_cli('build', **self.env)[2], 'build 0 ready both')
                self.assertUsed(self.together, packed)
                # off and on
                self.assertEqual(self.run_cli('off', **self.env)[2], 'off 0 ready both')
                self.assertUsed(self.game, packed)
                self.assertEqual(self.run_cli('on', **self.env)[2], 'on 0 ready on both')
                self.assertUsed(self.together, packed)
                # one patch less, no patches, nothing
                self.patches('0', '-01', **self.env)
                self.patches('0', '-00', **self.env)
                self.assertUsed(self.custom, packed)
                self.assertEqual(self.run_cli('on', **self.env)[2], 'on 0 ready on')
                self.assertRegex(self.patches('0', '0--', **self.env)[6], 'after 0 .* changed 0')
                after = self.tree(self.folder)
                self.assertEqual({name: data[:len(before[name])] for name, data in after.items()}, before)

    def test_rest_and_awake(self):
        """everything out before xcat, and all of it in again"""
        for packed in (False, True):
            with self.subTest(packed=packed):
                if packed:
                    self.pack()
                self.both()
                sleep = str(self.root / 'resting.txt')
                stock = self.tree(self.folder)
                same = lambda now: {name: data[:len(stock[name])] if packed and name in stock else data for name, data in now.items()} == stock
                self.assertEqual(self.patches('rest', sleep, **self.env)[2:], ['rest 0', 'resting 0'])
                self.assertEqual(self.tree(self.folder), stock)
                for how, switches in (('on', None), ('off', None), ('on', '-11'), ('on', '-01')):
                    self.run_cli('build', **self.env)
                    self.run_cli(how, **self.env)
                    if switches:
                        self.patches('0', switches, **self.env)
                    mine = self.tree(self.folder)
                    self.assertFalse(same(mine))
                    self.assertEqual(self.patches('rest', sleep, **self.env)[2:], ['rest 0', 'resting 1'])
                    self.assertTrue(same(self.tree(self.folder)))
                    # again changes nothing, and loses nothing
                    self.assertEqual(self.patches('rest', sleep, **self.env)[2:], ['rest 0', 'resting 1'])
                    self.assertEqual(self.patches('awake', sleep, **self.env)[2:], ['awake 1 left 0 resting 0'])
                    self.assertFalse(Path(sleep).exists())
                    self.assertEqual(self.tree(self.folder), mine)
                    self.patches('0', '000', **self.env)
                    self.run_cli('remove', **self.env)
                # its patches are gone: it stays in the list
                self.patches('0', '011', **self.env)
                self.patches('rest', sleep, **self.env)
                kept = self.root / 'kept.zip'
                shutil.move(self.root / 'patches' / 'some.zip', kept)
                self.assertEqual(self.patches('awake', sleep, **self.env)[-1], 'awake 0 left 1 resting 1')
                self.assertTrue(same(self.tree(self.folder)))
                shutil.move(kept, self.root / 'patches' / 'some.zip')
                self.assertEqual(self.patches('awake', sleep, **self.env)[-1], 'awake 1 left 0 resting 0')
                self.patches('0', '000', **self.env)

    def web(self, **files):
        shutil.rmtree(self.root / 'web', ignore_errors=True)
        (self.root / 'web').mkdir()
        return self.root / 'web'

    def release(self, repo, tag, files, there=(), early=False):
        """the newest one on a made-up github, there: files in the repo itself"""
        web = self.web()
        name = lambda link: ''.join('_' if one in '/:%?' else one for one in link)
        answer = {'url': 'x', 'tag_name': tag, 'name': 'a name', 'assets': [{'name': one, 'size': len(data), 'browser_download_url': f'https://github.com/{repo}/releases/download/{tag}/{one}'} for one, data in files.items()]}
        if early:
            (web / name(f'api.github.com/repos/{repo}/releases?per_page=1')).write_text(json.dumps([answer]))
        else:
            (web / name(f'api.github.com/repos/{repo}/releases/latest')).write_text(json.dumps(answer))
        for one, data in files.items():
            (web / name(f'github.com/{repo}/releases/download/{tag}/{one}')).write_bytes(data)
        for one, data in dict(there).items():
            (web / name(f'raw.githubusercontent.com/{repo}/{tag}/{quote(one)}')).write_bytes(data)

    def update(self, **env):
        done = subprocess.run([self.cli, 'update', self.recomps], capture_output=True, text=True,
                              env={**os.environ, 'UPDATE_WEB': str(self.root / 'web'), **env})
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return [line for line in done.stdout.splitlines() if not line.startswith('get ')]

    def test_update_from_its_repo(self):
        self.both()
        first = make_patch.make(self.game, self.custom)
        self.put_recomp([first], repo='some/game')
        self.assertEqual(self.run_cli('build', **self.env)[2], 'build 0 ready')
        self.patches('0', '111', **self.env)
        self.assertUsed(self.together, False)
        before = self.tree(self.recomps)
        # nothing newer, nothing there, no net, a version that is none
        for tag in ('build-1', 'build-0.9', 'build', ''):
            self.release('some/game', tag, {'0.rcp': first})
            self.assertEqual(self.update(), ['new 0', 'taken 0'])
            self.assertEqual(self.tree(self.recomps), before)
        self.web()
        self.assertEqual(self.update(), ['new 0', 'taken 0'])
        self.custom[-20:] = bytes(20)
        self.together[-20:] = bytes(20)
        second = make_patch.make(self.game, self.custom)
        ini = b'name = A Game\nplay = Online co-op\nversion = 2\nfile = online.xbe\npatch = 0.rcp\nfeature = more'
        # one of its files is missing or broken, or it would make another xbe: the old one stays
        for files in ({'recomp.ini': ini}, {'recomp.ini': ini, '0.rcp': second[:-9]}, {'recomp.ini': ini.replace(b'online.xbe', b'other.xbe'), '0.rcp': second},
                      {'recomp.ini': ini.replace(b'0.rcp', b'../0.rcp'), '0.rcp': second}):
            self.release('some/game', 'build-2', files)
            self.assertEqual(self.update()[1], 'taken 0')
            self.assertEqual(self.tree(self.recomps), before)
        self.release('some/game', 'build-2', {'recomp.ini': ini, '0.rcp': second})
        # it waits till somebody takes it
        self.assertEqual(self.update(UPDATE_LEAVE='1'), ['new 1', 'waiting Online co-op 2'])
        self.assertEqual({name: data for name, data in self.tree(self.recomps)['test'].items() if name != 'new'}, before['test'])
        self.assertEqual(self.run_cli(**self.env)[:1], ['recomps 1 bad 0'])
        # it is not got again the next time, and no net does not take it away
        waits = self.tree(self.recomps)
        for name in ('0.rcp', 'recomp.ini'):
            for one in (self.root / 'web').rglob(f'*build-2*{name}'):
                one.unlink()
        self.assertEqual(self.update(UPDATE_LEAVE='1'), ['new 1', 'waiting Online co-op 2'])
        self.web()
        self.assertEqual(self.update(UPDATE_LEAVE='1'), ['new 1', 'waiting Online co-op 2'])
        self.assertEqual(self.tree(self.recomps), waits)
        # a newer one takes its place
        self.release('some/game', 'build-3', {'recomp.ini': ini.replace(b'version = 2', b'version = 3'), '0.rcp': second})
        self.assertEqual(self.update(UPDATE_LEAVE='1'), ['new 1', 'waiting Online co-op 3'])
        # one that lost a file in the meantime is got again
        (self.recomps / 'test' / 'new' / '0.rcp').unlink()
        self.assertEqual(self.update(UPDATE_LEAVE='1'), ['new 1', 'waiting Online co-op 3'])
        self.assertEqual(self.update(), ['new 1', 'taken 1'])
        self.assertEqual(sorted(self.tree(self.recomps)['test']), ['0.rcp', 'recomp.ini'])
        self.assertRegex(self.run_cli(**self.env)[1], '^old')
        self.assertEqual(self.run_cli('build', **self.env)[2], 'build 0 ready both')
        self.assertUsed(self.together, False)
        # it still knows its repo, and has it now
        self.assertEqual(self.update(), ['new 0', 'taken 0'])

    def test_update_itself(self):
        home = self.root / 'launcher'
        shutil.copytree(self.recomps, home / 'recomps')
        old, new = xbe(200_000, 1), xbe(210_000, 2)
        (home / 'default.xbe').write_bytes(old)
        (home / 'found.txt').write_text('mine')
        self.recomps, keep = home / 'recomps', self.recomps
        patch = make_patch.make(self.game, self.custom)
        shutil.rmtree(self.recomps / 'test', ignore_errors=True)
        self.put_recomp([patch], name='same', version='3')
        self.put_recomp([patch], name='newer', version='2', repo='some/game')
        self.put_recomp([patch], name='older', version='5', repo='some/game')
        before = self.tree(home)

        def packed(**files):
            data = io.BytesIO()
            with zipfile.ZipFile(data, 'w', zipfile.ZIP_DEFLATED) as out:
                for name, content in files.items():
                    out.writestr(name, content)
            return data.getvalue()

        ini = 'name = A\nplay = B\nfile = online.xbe\nrepo = some/game\npatch = 0.rcp\nversion = '
        files = {'default.xbe': new, 'LICENSE.txt': b'x', 'recomps/../x.xbe': b'no'}
        for name, version in (('same', '3'), ('newer', '4'), ('older', '4'), ('another', '1')):
            files |= {f'recomps/{name}/recomp.ini': ini + version, f'recomps/{name}/0.rcp': patch}
        files['recomps/later/recomp.ini'] = ini + '0'

        def go(version, tag, data, name=None):
            self.release('some/launcher', tag, {name or f'Launcher-{tag.lstrip("v")}.zip': data})
            return self.update_self(version)

        good = packed(**files)
        for version, tag, data, name in (('0.9', 'v0.9', good, None), ('0.10', 'v0.9', good, None), ('0.8', 'v0.9', good, 'Other-0.9.zip')):
            self.assertEqual(go(version, tag, data, name), ['new 0', 'taken 0'])
            self.assertEqual(self.tree(home), before)
        # two in one release: the name says which version, the tag is the one of the other launcher
        for version, name, other in (('0.4', 'Launcher-0.4.zip', 'Other-0.9.zip'), ('0.4', 'Launcher-0.3.1.zip', 'Other-0.9.zip'),
                                     ('0.4', 'Launcher-0.5.zip', 'Launcher-0.6.zip'), ('0.4', 'Launcher-.zip', 'x.zip'), ('0.4', 'Launcher-new.zip', 'x.zip')):
            self.release('some/launcher', 'v0.9', {name: good, other: good})
            self.assertEqual(self.update_self(version), ['new 0', 'taken 0'], name)
            self.assertEqual(self.tree(home), before)
        os.environ['UPDATE_LEAVE'] = '1'
        for tag in ('v0.9.10', '0.9.10'):
            self.release('some/launcher', tag, {'Launcher-0.4.1.zip': good, 'Other-0.9.10.zip': b'x'})
            self.assertEqual(self.update_self('0.4'), ['new 1'])
            self.assertEqual(((home / 'updated.txt').read_bytes(), (home / 'update.zip').read_bytes()), (b'0.4.1', good))
            (home / 'updated.txt').unlink(), (home / 'update.zip').unlink()
        del os.environ['UPDATE_LEAVE']
        # broken ones change nothing, and are not got again
        for tag, data in (('v0.9', good[:-3000]), ('v0.10', packed(**{'default.xbe': b'not an xbe' * 30000})), ('v0.11', packed(**{'x.txt': b'x'}))):
            self.assertEqual(go('0.8', tag, data), ['new 1', 'taken 0'])
            self.assertEqual({name: one for name, one in self.tree(home).items() if name != 'updated.txt'}, before)
            self.assertEqual(self.update_self('0.8'), ['new 0', 'taken 0'])
        # switched off before it was put in: the next start still does it
        self.release('some/launcher', 'v0.12', {'Launcher-0.12.zip': good})
        os.environ['UPDATE_LEAVE'] = '1'
        self.addCleanup(os.environ.pop, 'UPDATE_LEAVE', None)
        self.assertEqual(self.update_self('0.8'), ['new 1'])
        self.assertEqual(self.update_self('0.8'), ['new 1'])
        del os.environ['UPDATE_LEAVE']
        self.assertEqual(self.update_self('0.8'), ['new 1', 'taken 1'])
        after = self.tree(home)
        self.assertEqual((after['default.xbe'], after['default.old'], after['found.txt']), (new, old, b'mine'))
        self.assertEqual(sorted(after), ['default.old', 'default.xbe', 'found.txt', 'recomps', 'updated.txt'])
        self.assertEqual({name: re.search(rb'version = (\d+)', one['recomp.ini'])[1] for name, one in after['recomps'].items()},
                         {'same': b'3', 'newer': b'4', 'older': b'5', 'another': b'1', 'later': b'0'})
        self.assertIn(b'repo', after['recomps']['same']['recomp.ini'])
        self.assertEqual({name: sorted(one) for name, one in after['recomps'].items() if name != 'later'},
                         {name: ['0.rcp', 'recomp.ini'] for name in ('same', 'newer', 'older', 'another')})
        self.assertEqual(self.update_self('0.12'), ['new 0', 'taken 0'])
        self.recomps = keep

    def update_self(self, version):
        done = subprocess.run([self.cli, 'update', self.root / 'launcher'], capture_output=True, text=True,
                              env={**os.environ, 'UPDATE_WEB': str(self.root / 'web'), 'UPDATE_SELF': version})
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return [line for line in done.stdout.splitlines() if not line.startswith('get ')]

    def test_update_a_patch_out_of_a_repo(self):
        """like Crystal Edition: only a recomp.ini to begin with, and its .jmp with a name too long for the console"""
        long = 'patches/Some Game 5454000F {720p} (NTSC) [Somebody].JMP'
        env = {'PATCHES_RECOMPS': str(self.recomps), 'PATCHES_FOLDER': str(self.root / 'patches')}
        shutil.rmtree(self.recomps, ignore_errors=True)
        self.put_recomp([], play='Crystal Edition', version='0', file='crystal.xbe', repo='some/one', patch='a.jmp', **{'from': 'a.jmp ' + long})
        self.assertEqual(self.run_cli(**env)[0], 'recomps 0 bad 0')
        made = {}
        for tag, value in (('1.10', 1), ('1.11', 2)):
            made[tag] = bytearray(self.game)
            made[tag][90000:90004] = bytes([value] * 4)
            _, data = self.jmp([('at', '15F90:' + f'{value:02X}' * 4)], zlib.crc32(self.game))
            self.release('some/one', tag, {'all.zip': b'zip'}, {long: data})
            self.assertEqual(self.update(), ['new 1', 'taken 1'])
            self.assertEqual(self.update(), ['new 0', 'taken 0'])
            self.assertRegex(self.run_cli(**env)[1], '^retail' if value == 1 else '^old')
            self.assertEqual(self.run_cli('build', **env)[2], 'build 0 ready')
            self.assertEqual(self.run_cli('on', **env)[2], 'on 0 ready on')
            self.assertUsed(made[tag], False)

    def delta(self, data, version='1', **more):
        shutil.rmtree(self.recomps, ignore_errors=True)
        self.put_recomp([], play='Couch co-op', version=version, file='coop.xbe', title=f'{TITLE:08X}', **more, patch='a.xdelta')
        if data is not None:
            (self.recomps / 'test' / 'a.xdelta').write_bytes(data)
        return {'PATCHES_RECOMPS': str(self.recomps), 'PATCHES_FOLDER': str(self.root / 'patches')}

    def test_an_xdelta_as_a_version(self):
        for packed in (False, True):
            with self.subTest(packed=packed):
                if packed:
                    self.pack()
                self.patched = bytearray(self.custom)
                self.patched[5000:5012] = self.game[5000:5012]
                wide = self.jmp([('one', *self.swap(5000, 12))], kind='Widescreen')
                top = bytearray(self.patched)
                self.patched[5000:5012] = self.game[5000:5012]
                self.put_patches(wide)
                env = self.delta(xdelta(self.game, self.patched))
                before = self.tree(self.folder)
                self.assertRegex(self.run_cli(**env)[1], '^retail')
                self.assertEqual(self.run_cli('build', **env)[2], 'build 0 ready')
                self.assertEqual(self.run_cli('on', **env)[2], 'on 0 ready on')
                self.assertUsed(self.patched, packed)
                self.patches('0', '-1', **env)
                self.assertUsed(top, packed)
                self.patches('0', '-0', **env)
                self.assertUsed(self.patched, packed)
                self.assertEqual(self.run_cli('remove', **env)[2], 'remove 1 retail')
                self.patches('0', '00', **env)
                after = self.tree(self.folder)
                self.assertEqual({name: data[:len(before[name])] for name, data in after.items()}, before)

    def test_an_xdelta_that_wants_the_same_bytes(self):
        self.patched = bytearray(self.game)
        self.put_patches(self.jmp([('one', *self.swap(5000, 12))], kind='Widescreen'))
        other = bytearray(self.game)
        other[5004:5008] = b'\1\2\3\4'
        env = self.delta(xdelta(self.game, other))
        self.run_cli('build', **env)
        self.run_cli('on', **env)
        self.assertIn('Couch co-op and Widescreen do not go together', self.patches('0', '-1', **env))
        self.assertUsed(other, False)

    def test_an_xdelta_for_another_version_of_the_game(self):
        """nothing in it says what it is for, only its checksums"""
        env = self.delta(xdelta(xbe(300_000, 5), self.custom))
        before = self.tree(self.folder)
        self.assertRegex(self.run_cli(**env)[1], '^unknown')
        self.assertNotIn(' 0 ready', self.run_cli('build', **env)[-1])
        self.assertEqual(self.tree(self.folder), before)

    def test_an_xdelta_without_checksums(self):
        plain = xdelta(self.game, self.custom, sums=False)
        self.assertEqual(self.run_cli(**self.delta(plain))[0], 'recomps 0 bad 1')
        for one, state in ((hashlib.sha256(xbe(300_000, 5)).hexdigest(), '^unknown'), (hashlib.sha256(self.game).hexdigest(), '^retail')):
            env = self.delta(plain, original=one)
            self.assertRegex(self.run_cli(**env)[1], state)
        self.assertEqual(self.run_cli('build', **env)[2], 'build 0 ready')
        self.run_cli('on', **env)
        self.assertUsed(self.custom, False)

    def test_a_broken_xdelta(self):
        good = xdelta(self.game, self.custom)
        for data in (b'', good[:4], good[:-7], good[:3] + b'\1' + good[4:], b'PK' + good):
            self.assertEqual(self.run_cli(**self.delta(data))[0], 'recomps 0 bad 1')

    def test_update_out_of_somebodys_release(self):
        """their file has its version in its name, or it is in a .zip"""
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, 'w', zipfile.ZIP_DEFLATED) as out:
            out.writestr('mod-v2.0/readme.txt', b'hello')
            out.writestr('mod-v2.0/Game (EU) Rev 0/default.xbe.xdelta', b'not this')
            out.writestr('mod-v2.0/Game (US) Rev 0/default.xbe.xdelta', xdelta(self.game, self.custom))
        packed = packed.getvalue()
        plain = xdelta(self.game, self.custom)
        inside = 'release:mod-v*.zip|*/Game (US) Rev 0/default.xbe.xdelta'
        for where, files, good in (
                ('release:mod_v*.xdelta', {'mod_v2.0.xdelta': plain, 'notes.txt': b''}, True),
                ('release:mod_v*.xdelta', {'mod_v2.0.txt': plain}, False),
                ('release:mod_v*.xdelta', {'mod_v2.0.xdelta': plain, 'mod_v2.1.xdelta': plain}, False),
                ('release:mod_v*.xdelta', {'mod_v2.0.xdelta': plain[:-3]}, False),
                (inside, {'mod-v2.0.zip': packed}, True),
                (inside, {'mod-v2.0.zip': packed[:-30]}, False),
                (inside.replace('US', 'JP'), {'mod-v2.0.zip': packed}, False),
                (inside.replace('US', '*'), {'mod-v2.0.zip': packed}, False)):
            with self.subTest(where=where, files=list(files)):
                env = self.delta(None, version='0', repo='some/one', **{'from': 'a.xdelta ' + where})
                self.assertEqual(self.run_cli(**env)[0], 'recomps 0 bad 0')
                self.release('some/one', 'v2.0', files)
                self.assertEqual(self.update()[1], f'taken {int(good)}')
                self.assertEqual(sorted(self.tree(self.recomps)['test']), ['a.xdelta', 'recomp.ini'] if good else ['recomp.ini'])
                if good:
                    self.assertEqual(self.update(), ['new 0', 'taken 0'])
                    self.assertRegex(self.run_cli(**env)[1], '^retail')
                    self.assertEqual(self.run_cli('build', **env)[2], 'build 0 ready')
                    self.run_cli('remove', **env)

    def test_update_from_a_pre_release(self):
        """only for one that says so"""
        where = {'from': 'a.xdelta release:mod_v*.xdelta'}
        for more, taken in (({}, 0), ({'early': 'no'}, 0), ({'early': 'yes'}, 1)):
            env = self.delta(None, version='0', repo='some/one', **more, **where)
            self.release('some/one', 'v0.38', {'mod_v0.38.xdelta': xdelta(self.game, self.custom)}, early=True)
            self.assertEqual(self.update()[1], f'taken {taken}')
        self.assertRegex(self.run_cli(**env)[1], '^retail')
        # the next one: it still knows that they count
        self.custom[-20:] = bytes(20)
        self.release('some/one', 'v0.39', {'mod_v0.39.xdelta': xdelta(self.game, self.custom)}, early=True)
        self.assertEqual(self.update(), ['new 1', 'taken 1'])
        self.assertEqual(self.update(), ['new 0', 'taken 0'])
        self.run_cli('build', **env)
        self.run_cli('on', **env)
        self.assertUsed(self.custom, False)

    def test_together_and_a_new_version_of_the_recomp(self):
        self.both()
        self.patches('0', '111', **self.env)
        self.custom[-20:] = bytes(20)
        self.together[-20:] = bytes(20)
        self.put_recomp([make_patch.make(self.game, self.custom)], version='2')
        self.assertRegex(self.run_cli(**self.env)[1], '^old')
        self.assertRegex(self.patches('0', **self.env)[2], 'changed 1')
        self.assertEqual(self.run_cli('build', **self.env)[2], 'build 0 ready both')
        self.assertUsed(self.together, False)

    def test_together_when_they_want_the_same_bytes(self):
        self.both()
        self.custom[90000:90004] = b'\7\7\7\7'
        self.put_recomp([make_patch.make(self.game, self.custom)])
        self.patches('0', '010', **self.env)
        before = self.tree(self.folder)
        self.assertEqual(self.run_cli('build', **self.env)[2], 'build 100 retailOnline co-op and 720p do not go together')
        self.assertEqual(self.tree(self.folder), before)
        # one that counts on where the game ends does not either
        self.put_patches(self.jmp([('end', 'APPEND:' + b'the end'.hex())], zlib.crc32(self.game)))
        self.patches('0', '00', **self.env)
        self.assertIn('Online co-op and 720p do not go together', self.patches('0', '11', **self.env))

    def test_together_without_the_patches_folder(self):
        """never quietly drops what is in the game"""
        self.both()
        self.patches('0', '011', **self.env)
        shutil.rmtree(self.root / 'patches')
        (self.root / 'patches').mkdir()
        before = self.tree(self.folder)
        self.assertEqual(self.run_cli('build', **self.env)[2], 'build 103 retail'.replace('103', str(self.NO_PATCHES)))
        self.assertEqual(self.tree(self.folder), before)

    NO_PATCHES = 9

    def test_somebodys_patch_as_a_version(self):
        """like Crystal Edition: a .jmp is all there is, and it is listed as a version of the game"""
        for packed in (False, True):
            with self.subTest(packed=packed):
                if packed:
                    self.pack()
                shutil.rmtree(self.recomps, ignore_errors=True)
                self.patched = bytearray(self.game)
                self.patched[90000:90004] = b'\1\2\3\4'
                self.patched += b'the end'
                name, data = self.jmp([('at', '15F90:01020304'), ('end', 'APPEND:' + b'the end'.hex())],
                                      zlib.crc32(self.game), notes='Crystal Edition 1.05 for it.')
                self.put_recomp([], play='Crystal Edition', file='crystal.xbe', instead='crystal edition', patch='c.jmp')
                (self.recomps / 'test' / 'c.jmp').write_bytes(data)
                wide = self.jmp([('one', *self.swap(5000, 12))], kind='Widescreen')
                top = bytearray(self.patched)
                self.patched[5000:5012] = self.game[5000:5012]
                self.put_patches((name, data), wide)
                env = {'PATCHES_RECOMPS': str(self.recomps), 'PATCHES_FOLDER': str(self.root / 'patches')}
                before = self.tree(self.folder)
                self.assertRegex(self.run_cli(**env)[1], '^retail')
                self.assertEqual(self.run_cli('build', **env)[2], 'build 0 ready')
                self.assertEqual(self.run_cli('on', **env)[2], 'on 0 ready on')
                self.assertUsed(self.patched, packed)
                lines = self.patches('0', '-1', **env)
                self.assertEqual(lines[3:5], ['[x] Crystal Edition||ur patches go on top of it', '[ ] Widescreen|somebody|a note'])
                self.assertUsed(top, packed)
                self.assertEqual(self.run_cli('remove', **env)[2], 'remove 1 retail')
                self.patches('0', '00', **env)
                after = self.tree(self.folder)
                self.assertEqual({name: data[:len(before[name])] for name, data in after.items()}, before)
        # not for another version of the game
        other = xbe(300_000, 7)
        self.put_game(self.drive / 'Games' / 'Other', other)
        self.assertTrue(any(line.startswith('unknown') and line.endswith('Other') for line in self.run_cli(**env)))

    def test_a_version_with_another_title_id(self):
        """the double pack's Crystal Edition calls itself the other Vice City"""
        self.both()
        struct.pack_into('<I', self.custom, CERTIFICATE + 8, TITLE + 1)
        struct.pack_into('<I', self.together, CERTIFICATE + 8, TITLE + 1)
        self.put_recomp([make_patch.make(self.game, self.custom)])
        self.run_cli('build', **self.env)
        self.run_cli('on', **self.env)
        self.assertRegex(self.patches(**self.env)[1], f'^{TITLE:08X}')
        self.patches('0', '-11', **self.env)
        self.assertUsed(self.together, False)

    def test_the_collection_goes_before_an_older_copy(self):
        self.two_patches()
        folder = self.root / 'patches'
        shutil.copy(folder / 'some.zip', folder / 'jays-magic-patches.zip')
        self.assertEqual(self.patches()[0], 'patches 2')

    def test_patches_that_do_not_fit(self):
        self.patched = bytearray(self.game)
        good = self.swap(5000, 12)
        half = [('a', *good), ('b', '11' * 20, '22' * 20), ('c', *self.swap(6000, 12))]
        for patch, says in (
                (self.jmp([('at', '100:01')], 0x12345678), 'other 1 unsure 0'),             # another version
                (self.jmp([('at', '100:01')]), 'other 0 unsure 1'),                         # any version, at a fixed place?
                (self.jmp([('end', 'APPEND:01')]), 'other 0 unsure 1'),
                (self.jmp([('x', '11' * 20, '22' * 20)]), 'other 1 unsure 0'),              # not in there
                (self.jmp([('x', '00', '01')]), 'other 0 unsure 1'),                        # in there everywhere
                (self.jmp([('x', good[0], good[1][2:])]), 'other 0 unsure 1'),              # shorter
                (self.jmp([('x', good[0])]), 'other 0 unsure 1'),
                (self.jmp([('x', '5G', '66')]), 'other 0 unsure 1'),
                (self.jmp([('at', 'FFFFFFFF:01')], zlib.crc32(self.game)), 'other 1 unsure 0'),
                (self.jmp([]), 'other 0 unsure 1'),
                (self.jmp(half), 'rows 1 other 0')):
            with self.subTest(patch=patch[1][-60:], says=says):
                self.put_patches(patch)
                lines = self.patches('0')
                self.assertIn(says, lines[2])
                self.assertEqual(self.files(), ['default.xbe'])
        self.assertEqual(lines[3], '[ ] 720p (partly)|somebody|a note')

    def test_patches_that_clash(self):
        self.patched = bytearray(self.game)
        one = self.jmp([('x', *self.swap(5000, 12))], kind='720p')
        two = self.jmp([('x', *self.swap(5000, 12, 2))], kind='Widescreen')
        far = self.jmp([('x', *self.swap(9000, 12, 3))], kind='480p')
        crc = zlib.crc32(self.game)
        over = self.jmp([('x', '1390:0102')], crc, kind='misc', notes='other')
        self.put_patches(one, two, far, over)
        before = self.tree(self.folder)
        for on, says in (('0110', '720p and Widescreen do not go together'), ('0101', '720p and other do not go together'),
                         ('1110', 'Widescreen does not go with the others that are on')):
            lines = self.patches('0', on)
            self.assertEqual(lines[7], says)
            self.assertIn('after 100', lines[8])
            self.assertEqual(self.tree(self.folder), before)
        self.assertIn('after 0', self.patches('0', '1100')[7])

    def test_parts_that_are_off(self):
        self.patched = bytearray(self.game)
        main = ('x', *self.swap(5000, 12))
        without = bytes(self.patched)
        self.put_patches(self.jmp([main, ('[-] more', *self.swap(9000, 12))]))
        self.assertEqual(self.patches('0', '10')[3:5], ['[ ] 720p|somebody|a note', '  [ ] more|somebody|'])
        self.assertEqual(self.content('default.xbe'), without)
        self.patches('0', '11')
        self.assertEqual(self.content('default.xbe'), self.patched)
        self.assertEqual(self.patches('0')[4], '  [x] more|somebody|')

    def test_what_the_notes_say(self):
        self.patched = bytearray(self.game)
        part = ('x', *self.swap(5000, 12))
        for notes, says in (('Apply to "PD1.xbe", not "default.xbe"', None), ('upscaled, apply to HL2_XBOX.xbe, ok', None),
                            ('Must be applied to "Morrowind.xbe" (not Default.xbe)', None),
                            ('<br>Do not patch "default.xbe".<br>', None), ('Must replace original "default.xbe".', 'Must replace original "default.xbe".'),
                            ('720p<br><b>nice</b><br>x < 3', '720p nice x < 3'), ('all 3 xbes', 'all 3 xbes'),
                            ('n' * 3000, 'n' * 99), ('<' * 50 + '<b', '<' * 50)):
            with self.subTest(notes=notes[:60]):
                self.put_patches(self.jmp([part], notes=notes))
                lines = self.patches('0')
                self.assertIn('rows 1 other 0' if says else 'rows 0 other 1', lines[2])
                self.assertEqual(lines[3:], [f'[ ] 720p|somebody|{says}'] if says else [])

    def test_says_what_version(self):
        self.patched = bytearray(self.game)
        struct.pack_into('<I', self.game, CERTIFICATE + 0xA0, 4)
        struct.pack_into('<I', self.game, CERTIFICATE + 0xAC, 3)
        self.put_game(self.folder, self.game)
        crc = zlib.crc32(self.game)
        other = self.jmp([('at', '100:01')], 0x12345678)
        two = self.jmp([('at', '100:01')], 0x12345678, kind='Misc')
        old = self.jmp([('x', '11' * 20, '22' * 20)], kind='old')
        self.put_patches(other, (two[0], two[1].replace(b'{12345678}', b'{12345678} {00000001}')),
                         (old[0], old[1].replace(f'version={TITLE:08X}'.encode(), f'version={TITLE:08X} [00000002]'.encode())),
                         self.jmp([('at', '100:01')], kind='blind'), self.jmp([('x', '11', '22')], kind='z', notes='for PD1.xbe'),
                         self.jmp([('at', '100:01')], crc, kind='good'))
        lines = self.patches('0', PATCHES_OUT='1')
        self.assertIn('rows 1 other 4 unsure 1', lines[2])
        self.assertEqual(lines[3:], [f'urs is {crc:08X}, v3, PAL', 'no 720p|for 12345678, NTSC', 'no Misc|for 12345678 +1 more, NTSC',
                                     'no old|for another version, v2, NTSC', 'no blind|no way to check it, NTSC',
                                     'no z|for PD1.xbe, urs does not have that', '[ ] good|somebody|a note'])

    # ---------- trainers

    def cheat_game(self):
        """a game that has a real header, unlike the others here"""
        head = made.small_xbe()
        self.game = bytearray(random.Random(3).randbytes(300_000))
        self.game[:0x3000] = head
        self.game[0x1000:0x3000] = random.Random(4).randbytes(0x2000)
        struct.pack_into('<4I', self.game, 0x300 + 56 + 4, 0x12000, 0x60000, 0x2000, 300_000 - 0x2000)
        struct.pack_into('<I', self.game, 0x10C, 0x70000)
        self.custom = custom_of(self.game)
        self.custom[0x400:0x1000] = self.game[0x400:0x1000]
        self.put_game(self.folder, self.game)

    def cheats(self, count=3):
        return made.etm(lambda switches, wants: b'\xC3', count, (TITLE,))

    def assertCheats(self, data, on, was, count=3):
        """the xbe that was, with a trainer that has these cheats on"""
        self.assertTrue(made.same_but_one(was, data))
        table = made.U(data, 0x120) - 0x10000 + (made.U(data, 0x11C) - 1) * 56
        raw, size = struct.unpack_from('<2I', data, table + 12)
        self.assertEqual(raw + size, len(data))
        inside = bytes(data[raw:])
        self.assertEqual(data[table + 36:table + 56], hashlib.sha1(struct.pack('<I', size) + inside).digest())
        at = inside.index(b'\x44\x4C') if 0 else inside.index(b'A Game\0somebody\0')
        names = 4 * (count + 3)
        self.assertEqual(list(inside[at - names - count:at - names]), on)
        self.assertEqual(data[0x1000:len(was)], was[0x1000:])

    def used(self):
        """what starts: out of the folder, or out of the image"""
        return self.content('default.xbe')

    def test_trainers(self):
        self.cheat_game()
        before = self.tree(self.folder)
        for name, data in (('cheats.etm', self.cheats()), ('cheats.xbtf', None)):
            with self.subTest(name=name):
                if not data:
                    data = made.scramble(made.etm(lambda switches, wants: b'\xC3', 3, (TITLE,), 1))
                for packed in (True, False):
                    self.put_patches((name, data), packed=packed)
                    self.assertEqual(self.patches()[0], 'patches 1')
                    lines = self.patches('0')
                    self.assertIn('rows 4 other 0', lines[2])
                    self.assertEqual([line.strip()[4:].split('|')[0] for line in lines[3:7]], ['trainer', 'cheat 0', 'cheat 1', 'cheat 2'], lines)
                    self.assertIn('after 0', ' '.join(self.patches('0', '1101')))
                    self.assertCheats(self.used(), [1, 0, 1], self.game)
                    self.assertEqual(self.content('default-original.xbe'), self.game)
                    self.assertEqual([line.strip()[1] for line in self.patches('0')[3:7]], list('xx x'))
                    self.patches('0', '1010')
                    self.assertCheats(self.used(), [0, 1, 0], self.game)
                    self.patches('0', '0000')
                    self.assertEqual(self.tree(self.folder), before)

    def test_a_trainer_with_one_cheat(self):
        self.cheat_game()
        self.put_patches(('one.etm', self.cheats(1)))
        lines = self.patches('0')
        self.assertIn('rows 1 ', lines[2])
        self.patches('0', '1')
        self.assertCheats(self.used(), [1], self.game, 1)

    def test_a_trainer_with_patches_and_a_recomp(self):
        self.cheat_game()
        self.both()
        folder = self.root / 'patches'
        (folder / 'cheats.etm').write_bytes(self.cheats())
        env = self.env
        lines = self.patches('0', **env)
        rows = [line.strip()[4:].split('|')[0] for line in lines if line.strip()[:1] == '[']
        self.assertEqual(len(rows), 7, lines)
        want = ''.join('1' if row not in ('cheat 1',) else '0' for row in rows)
        lines = self.patches('0', want, **env)
        self.assertIn('after 0', ' '.join(lines))
        self.assertCheats(self.used(), [1, 0, 1], self.together)
        self.patches('0', '0' * len(rows), **env)
        self.assertEqual(self.used(), self.game)

    def test_a_trainer_in_an_image(self):
        self.cheat_game()
        self.pack()
        self.put_patches(('cheats.etm', self.cheats()))
        lines = self.patches('0', '1100')
        self.assertIn('after 0', ' '.join(lines))
        self.assertIn('state 3 on 1 changed 0', self.patches('0')[2])
        with self.assertRaises(AssertionError):
            self.assertInside(self.game)

    def test_a_trainer_that_has_no_place(self):
        """(the games in the other tests have a header full of nonsense)"""
        self.put_patches(('cheats.etm', self.cheats()))
        before = self.tree(self.folder)
        self.patches('0')
        self.patches('0', '1111')
        self.assertEqual(self.tree(self.folder), before)

    def test_broken_trainers(self):
        self.cheat_game()
        before = self.tree(self.folder)
        good, scrambled = self.cheats(), made.scramble(made.etm(lambda switches, wants: b'\xC3', 3, (TITLE,), 1))
        rng = random.Random(8)
        for turn in range(60):
            data = bytearray((good, scrambled)[turn % 2])
            data = data[:rng.randrange(1, len(data) + 1)] if turn % 3 else data
            for _ in range(rng.randrange(1, 4)):
                data[rng.randrange(min(len(data), 90))] = rng.randrange(256)
            self.put_patches((('a.etm', 'a.xbtf')[turn % 2], bytes(data)), packed=turn % 4 < 2)
            if self.patches()[0] != 'patches 0' and len(self.patches()) > 1:
                rows = sum(line.strip()[:1] == '[' for line in self.patches('0'))
                self.patches('0', '1' * rows)
                self.patches('0', '0' * rows)
                self.assertEqual(self.tree(self.folder), before)

    def test_title_updates(self):
        self.patched = bytearray(self.game)
        self.put_patches(self.jmp([('x', *self.swap(5000, 12))], name='Other Name'))
        update = self.drive / 'TDATA' / f'{TITLE:08x}' / '$u'
        self.put_game(update, self.game)
        self.put_game(self.drive / 'UDATA' / 'x', self.game)
        self.assertEqual([line.split('|')[1] for line in self.patches()[1:]], ['A Game', 'A Game update'])
        self.patches('1', '1')
        self.assertEqual((update / 'default.xbe').read_bytes(), self.patched)
        self.assertEqual(self.content('default.xbe'), self.game)
        (self.folder / 'default.xbe').unlink()
        self.assertEqual([line.split('|')[1] for line in self.patches()[1:]], ['Other Name update'])

    # ---------- files a patch needs

    def merged(self, game, more):
        game = dict(game)
        for name, data in more.items():
            old = next((one for one in game if one.upper() == name.upper()), name)
            game[old] = self.merged(game.get(old, {}), data) if isinstance(data, dict) else data
        return game

    def write_tree(self, folder, files):
        folder.mkdir(parents=True, exist_ok=True)
        for name, data in files.items():
            self.write_tree(folder / name, data) if isinstance(data, dict) else (folder / name).write_bytes(data)

    MORE = {'hd_config.ini': b'one = 1\r\n' * 300, 'TEXT.TXT': b'another text', 'default.xbe': b'never this one',
            'levels': {'level 3.pak': b'3' * 5000, 'new.pak': b'', **{f'a new one with a long name {i}.pak': bytes([i]) * i for i in range(90)}},
            'New Folder': {'inside': {'deep.bin': b'deep' * 700}, 'empty': {}}, 'nothing here': {'something.txt': b'now there is'}}

    def test_files_that_go_in_an_image(self):
        for way in (dict(), dict(kind='iso'), dict(cuts=(41, 200)), dict(cuts=(33, 100), kind='iso'), dict(kind='iso', start=0x30600)):
            with self.subTest(**way):
                shutil.rmtree(self.folder / 'proteus-files', ignore_errors=True)
                self.pack(**way)
                self.two_patches()
                start, before = way.get('start', 0), {one.name: one.read_bytes() for one in self.folder.iterdir()}
                self.write_tree(self.folder / 'proteus-files', self.MORE)
                self.assertIn('after 0', self.patches('0', '11')[5])
                want = self.merged(self.inside, {**self.MORE, 'default.xbe': bytes(self.patched)})
                self.assertEqual(images.files_of(self.images(), start), want)
                self.assertIn('on 1 changed 0', self.patches('0')[2])
                (self.folder / 'proteus-files' / 'hd_config.ini').write_bytes(b'one = 2')       # another one: it notices
                self.assertIn('on 1 changed 1', self.patches('0')[2])
                self.patches('0', '11')
                want['hd_config.ini'] = b'one = 2'
                self.assertEqual(images.files_of(self.images(), start), want)
                self.run_cli('off')
                self.patches('0', '00')
                after = {one.name: one.read_bytes()[:len(before[one.name])] for one in self.folder.iterdir() if one.is_file()}
                self.assertEqual(after, before)

    def images(self):
        return [one.read_bytes() for one in sorted(self.folder.iterdir()) if one.suffix in ('.cci', '.iso')]

    def test_files_that_cannot_go_in(self):
        self.pack()
        self.two_patches()
        before = self.images()
        for more in ({'levels': b'a file with the name of a folder'}, {'text.txt': {'the other way': b'around'}}):
            shutil.rmtree(self.folder / 'proteus-files', ignore_errors=True)
            self.write_tree(self.folder / 'proteus-files', more)
            self.assertIn('after 2', self.patches('0', '11')[5])
            self.assertEqual(self.images(), before)
        shutil.rmtree(self.folder / 'proteus-files')
        self.write_tree(self.folder / 'proteus-files', self.MORE)
        for full in ('3000', '100000', '330000'):
            self.assertIn('after 2', self.patches('0', '11', RECOMP_FULL=full)[5])
            self.assertEqual(self.images(), before)
        for cut in range(1, 12):
            self.patches('0', '11', RECOMP_CUT_WRITE=str(cut * 14))
            self.assertIn(images.files_of(self.images())['default.xbe'], (bytes(self.game), bytes(self.patched)))
            self.patches('0', '00')
            self.assertEqual(self.images(), before)

    def second(self, crc=None, notes='Apply this patch to "Bond.xbe", not "default.xbe".'):
        """a game with two more xbes, and patches for them written the ways people do"""
        self.bond, self.driving = xbe(150_000, 21), xbe(120_000, 22)
        # (written like the patches do: linux takes bond.xbe for another file, an xbox does not)
        self.other = {'Bond.xbe': bytes(self.bond), 'Driving.xbe': bytes(self.driving)}
        self.patched = bytearray(self.game)
        both = [('Default.xbe - fix', *self.swap(5000, 12))]
        self.new_bond, self.new_driving = bytearray(self.bond), bytearray(self.driving)
        self.new_driving[7000:7012] = b'driving here'
        both.append(('[Apply only to "Driving.xbe"] fix [-]', self.driving[7000:7012].hex(), b'driving here'.hex()))
        self.new_bond[30000:30004] = b'fast'
        only = [('60 fps', '0x7530:' + b'fast'.hex())]
        self.put_patches(self.jmp(only, crc or zlib.crc32(self.bond), kind='Misc', notes=notes), self.jmp(both, kind='480i Fix'))
        # rows: 0 480i Fix, 1 60 fps

    def test_more_than_one_xbe(self):
        self.second()
        self.write_tree(self.folder, self.other)
        before = self.tree(self.folder)
        lines = self.patches('0')
        self.assertIn('rows 2 other 0 unsure 0 state 1 on 0 changed 0', lines[2])
        self.assertEqual(lines[3:], ['[ ] 480i Fix|somebody|goes in default.xbe + Driving.xbe', '[ ] 60 fps|somebody|goes in Bond.xbe'])
        self.assertIn('after 0', self.patches('0', '11')[5])
        want = {'default.xbe': bytes(self.patched), 'default-original.xbe': bytes(self.game), 'bond.xbe': bytes(self.new_bond),
                'bond-original.xbe': bytes(self.bond), 'driving.xbe': bytes(self.new_driving), 'driving-original.xbe': bytes(self.driving)}

        def xbes():
            return {name.lower(): data for name, data in self.tree(self.folder).items() if name.lower().endswith('.xbe') or isinstance(data, dict)}

        self.assertEqual(xbes(), want)
        self.assertIn('changed 0', self.patches('0')[2])
        # only the other one: default.xbe is the player's own again
        self.assertIn('after 0', self.patches('0', '01')[5])
        self.assertEqual(xbes(), {'default.xbe': bytes(self.game), 'bond.xbe': bytes(self.new_bond), 'bond-original.xbe': bytes(self.bond),
                                  'driving.xbe': bytes(self.driving)})
        lines = self.patches('0')
        self.assertIn('state 1 on 0 changed 0', lines[2])
        self.assertEqual([line[:3] for line in lines[3:]], ['[ ]', '[x]'])
        self.assertTrue(self.patches()[1].split('|')[2] == '1')
        # somebody puts another one over it: that is theirs, and nothing of it gets lost
        (self.folder / 'Bond.xbe').write_bytes(b'XBEH' + bytes(5000))
        self.assertIn('rows 1 other 1', self.patches('0')[2])
        (self.folder / 'Bond.xbe').write_bytes(self.new_bond)
        self.assertIn('after 0', self.patches('0', '00')[5])
        self.assertEqual({name.lower(): data for name, data in self.tree(self.folder).items()}, {name.lower(): data for name, data in before.items()})

    def test_more_than_one_xbe_in_an_image(self):
        for way in (dict(), dict(kind='iso'), dict(cuts=(41, 200))):
            with self.subTest(**way):
                shutil.rmtree(self.folder / 'proteus-files', ignore_errors=True)
                self.second()
                self.pack(**way)
                self.inside.update(self.other)
                data = images.iso(self.inside, 0)
                for old in self.images_paths():
                    old.unlink()
                pieces = images.parts(data, *way.get('cuts', ()))
                kind = way.get('kind', 'cci')
                for index, piece in enumerate(pieces):
                    number = f'.{index + 1}' if len(pieces) > 1 else ''
                    (self.folder / f'A Game (USA){number}.{kind}').write_bytes(images.cci(piece) if kind == 'cci' else piece)
                before = self.tree(self.folder)
                # (a file of the player's with the same name: the patched one goes first)
                self.write_tree(self.folder / 'proteus-files', {'Bond.xbe': b'?', 'more.ini': b'x'})
                for rows, new in (('11', {'default.xbe': self.patched, 'Bond.xbe': self.new_bond, 'Driving.xbe': self.new_driving}),
                                  ('01', {'default.xbe': self.game, 'Bond.xbe': self.new_bond, 'Driving.xbe': self.driving})):
                    self.assertIn('after 0', self.patches('0', rows)[5])
                    want = self.merged(self.inside, {'more.ini': b'x', **{name: bytes(one) for name, one in new.items()}})
                    self.assertEqual(images.files_of(self.images(), 0), want)
                    lines = self.patches('0')
                    self.assertIn('on 1 changed 0', lines[2])
                    self.assertEqual([line[1] for line in lines[3:]], [' x'[int(one)] for one in rows])
                self.patches('0', '00')
                shutil.rmtree(self.folder / 'proteus-files')
                self.assertEqual(self.tree(self.folder), before)

    def test_some_of_it_is_there_already(self):
        self.patched = bytearray(self.game)
        (a, a_new), (b, b_new) = self.swap(5000, 12), self.swap(70000, 9, 2)
        self.put_patches(self.jmp([('one', a, a_new), ('two', b, b_new)]))
        self.game[5000:5012] = bytes.fromhex(a_new)
        self.put_game(self.folder, self.game)
        self.assertEqual(self.patches('0')[3], '[ ] 720p|somebody|a note')
        self.assertIn('after 0', self.patches('0', '1')[4])
        self.assertEqual(self.content('default.xbe'), self.patched)
        self.patches('0', '0')
        self.put_game(self.folder, self.patched)                # all of it: nothing to do
        self.assertIn('rows 0 other 1', self.patches('0')[2])

    def images_paths(self):
        return [one for one in sorted(self.folder.iterdir()) if one.suffix in ('.cci', '.iso')]

    def test_another_xbe_that_does_not_fit(self):
        self.second()
        lines = self.patches('0', PATCHES_OUT='1')              # the game has only default.xbe
        self.assertIn('rows 0 other 2', lines[2])
        self.assertIn('no Misc|for Bond.xbe, urs does not have that', lines)
        self.write_tree(self.folder, self.other)
        self.second(crc=zlib.crc32(self.game))                  # some have the code of the disc's default.xbe
        self.assertIn('rows 2 other 0', self.patches('0')[2])
        self.second(crc=0x12345678)
        lines = self.patches('0', PATCHES_OUT='1')
        self.assertIn(f'no Misc|for Bond.xbe 12345678. thats {zlib.crc32(self.bond):08X} here', lines)
        for notes, says in (('the output file should be named "bond.xbe"', 'makes one more xbe, cant do that'),
                            ('do not patch default.xbe', 'for another xbe, does not say which')):
            self.second(notes=notes)
            self.assertIn('no Misc|' + says, self.patches('0', PATCHES_OUT='1'))

    def test_power_cut_with_more_xbes(self):
        self.second()
        self.write_tree(self.folder, self.other)
        before = {name.lower(): data for name, data in self.tree(self.folder).items()}

        def check(env, first):
            if first:
                self.patches('0', first)
            self.patches('0', '11', **env)
            # whatever was left: every one is there, or its own one is, and all off brings all of it back
            now = {name.lower(): data for name, data in self.tree(self.folder).items()}
            for name, own in (('bond', self.bond), ('driving', self.driving)):
                self.assertIn(bytes(own), (now.get(name + '.xbe'), now.get(name + '-original.xbe')), env)
            self.patches('0', '00')
            self.patches('0', '00')
            self.assertEqual({name.lower(): data for name, data in self.tree(self.folder).items()}, before, env)

        for first in ('', '01', '11'):
            for cut in range(1, 12):
                check({'RECOMP_CUT': str(cut)}, first)
        for full in ('1000', '100000', '250000', '350000', '500000', '570000'):
            check({'RECOMP_FULL': full}, '')

    def extras(self, path, name, which, *way, image='-'):
        done = subprocess.run([self.cli, 'extras', path, name, self.folder, image, str(which), *way], capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.replace('\\', '/').splitlines()

    def test_where_a_file_goes(self):
        got = self.root / 'got.tmp'
        got.write_bytes(b'new')
        self.write_tree(self.folder, {'System': {'default.ini': b'old', 'more': {}}, 'a.bin': b'1'})
        self.assertEqual(self.extras(got, 'Default.ini', -2), ['got 1 zip 0 left out 0', '- Default.ini 3', 'at 1 /System|more/ default.ini '])
        # (with the same letters: linux takes Default.ini for another file, an xbox does not)
        self.assertEqual(self.extras(got, 'default.ini', 0)[-1], 'put 0')
        files = {name.lower(): data for name, data in self.tree(self.folder / 'System').items()}
        self.assertEqual(files, {'default.ini': b'new', 'default.ini.old': b'old', 'more': {}})
        got.write_bytes(b'newer')                               # .old stays what the game came with
        self.extras(got, 'default.ini', 0)
        files = {name.lower(): data for name, data in self.tree(self.folder / 'System').items()}
        self.assertEqual(files, {'default.ini': b'newer', 'default.ini.old': b'old', 'more': {}})
        self.assertEqual(self.extras(got, 'hd.ini', 0, 'System', 'more', '..', '..')[2], 'at 1 |System/ a.bin default.xbe ')
        self.assertEqual(self.content('hd.ini'), b'newer')
        self.assertEqual(self.extras(got, 'x.ini', -2, 'a.bin')[2][:4], 'at 0')
        for name in ('../x.ini', 'a/../../x.ini', '..', 'x' * 43, 'a:b', ''):
            self.assertEqual(self.extras(got, name, 0)[0][:5], 'got 0', name)
        shutil.rmtree(self.folder / 'System')
        self.pack()
        image = 'A Game (USA).cci'
        self.assertEqual(self.extras(got, 'Two.bin', 0, image=image)[2], 'at 1 deep/deeper|one.bin Two.bin ')
        self.assertEqual(self.tree(self.folder / 'proteus-files'), {'deep': {'deeper': {'Two.bin': b'newer'}}})
        self.assertEqual(self.extras(got, 'x.ini', -2, 'deep', 'deeper', '..', image=image)[2], 'at 1 deep|deeper/ ')
        self.assertEqual(self.extras(got, 'x.ini', -2, '..', image=image)[2][:4], 'at 0')

    def test_a_zip_with_files(self):
        got = self.root / 'got.tmp'
        with zipfile.ZipFile(got, 'w', zipfile.ZIP_DEFLATED) as out:
            for name, data in (('Mod/a.arc', b'a' * 70000), ('Mod/sub/b.bin', b'b'), ('Mod/empty.bin', b''), ('Mod/Readme.txt', b'read'),
                               ('picture.png', b'png'), ('Mod/../../out.bin', b'!'), ('/out.bin', b'!'), ('Mod/' + 'x' * 43, b'!')):
                out.writestr(name, data)
        lines = self.extras(got, 'x.zip', -1)
        self.assertEqual((lines[0], lines[-1]), ('got 5 zip 1 left out 3', 'put 0'))
        self.assertEqual(self.tree(self.folder), {'a.arc': b'a' * 70000, 'sub': {'b.bin': b'b'}, 'empty.bin': b'', 'default.xbe': bytes(self.game)})
        self.assertEqual(sorted(one.name for one in self.root.iterdir()), ['drive', 'got.tmp', 'recomps'])
        self.assertEqual(self.extras(got, 'Readme.txt', 3)[-1], 'put 0')
        self.assertEqual(self.content('Readme.txt'), b'read')
        got.write_bytes(got.read_bytes()[:-30])
        self.assertEqual(self.extras(got, 'x.zip', -1)[0][:5], 'got 0')

    def test_links(self):
        self.patched = bytearray(self.game)
        part = ('x', *self.swap(5000, 12))
        for notes, link in (('Get it:<br>https://a.b/c%20d/hd.ini<br>ok', 'https://a.b/c%20d/hd.ini'), ('see http://a.b/x.zip.', 'http://a.b/x.zip'),
                            ('https://github.com/x n https://a.b/(1)/y.cfg', 'https://a.b/(1)/y.cfg'), ('https://a.b/x.xbe', None),
                            ('http://', None), ('https://a.b/' + 'x' * 500 + '.ini', None)):
            with self.subTest(notes=notes[:50]):
                self.put_patches(self.jmp([part], notes=notes))
                self.assertEqual([line[5:] for line in self.patches('0', PATCHES_OUT='1') if line[:5] == 'link '], [link] if link else [])

    @unittest.skipIf(os.name == 'nt', 'the launcher has no network on this one')
    def test_names_and_versions(self):
        self.patched = bytearray(self.game)
        patch = self.jmp([('x', *self.swap(5000, 12))], name='Wrong Name')
        old = f'version={TITLE:08X}'.encode()
        self.put_patches((patch[0], patch[1].replace(old, b'version=[00000001] + ' + old[8:])))
        for name, title in (('zebra', TITLE), ('Yak (Usa)', TITLE), ('(x) y', TITLE), ('Prototype', 1)):
            self.put_game(self.drive / 'Games' / name, xbe(9000, 3, title))
        self.assertEqual([line.split('|')[1] for line in self.patches()[1:]], ['(x) y', 'A Game', 'Yak', 'zebra'])

    def test_loose_patches_and_pf(self):
        self.patched = bytearray(self.game)
        old, new = self.swap(5000, 12)
        head = f'# title: A Game\n# titleid: {TITLE:08X}\n# type: 720p patch\n# author: rocky\n\n'
        struct.pack_into('<I', self.patched, CERTIFICATE + 0xA0, 0x80000007)
        text = f'CP|default.xbe|default_720p.xbe\nHR|default_720p.xbe|1|{old}|{new}\nSR|default_720p.xbe|80000007\n'
        self.put_patches(('a.pf', (head + text).encode()), packed=False)
        self.assertEqual(self.patches('0', '1')[3], '[ ] 720p|rocky|')
        self.assertEqual(self.content('default.xbe'), self.patched)
        self.patches('0', '0')
        for bad in ('RN|a.bin|b.bin\n', 'HR|other.xbe|1|00|01\n', 'RM|file.bin\n', 'HR|default_720p.xbe|1|0011|01\n', '|\n', 'XX|a\n'):
            with self.subTest(bad=bad):
                self.put_patches(('a.pf', (head + text + bad).encode()), packed=False)
                self.assertIn('rows 0 other 0 unsure 1', self.patches('0')[2])

    def test_broken_patches_from_other_people(self):
        """nonsense in, nothing out of place"""
        self.two_patches()
        path = self.root / 'patches' / 'some.zip'
        good, rng, before = path.read_bytes(), random.Random(4), self.tree(self.folder)
        loose_one = self.jmp([('one', *self.swap(5000, 12))])[1]

        def one(seed):
            rng = random.Random(seed)
            root = self.root / f'broken {seed}'
            root.mkdir()
            for name, data in (('some.zip', good), ('a.jmp', loose_one)):
                data = bytearray(data)
                for _ in range(rng.randrange(1, 6)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
                (root / name).write_bytes(data[:rng.randrange(len(data))] if seed % 3 == 0 else data)
            return subprocess.run([self.cli, 'patches', root, self.drive, '0'], capture_output=True, timeout=60)

        with ThreadPoolExecutor(8) as pool:
            for seed, done in enumerate(pool.map(one, range(120))):
                self.assertEqual((seed, done.returncode, done.stderr), (seed, 0, b''))
        self.assertEqual(self.tree(self.folder), before)
        path.write_bytes(rng.randbytes(5000))
        self.assertEqual(self.patches(), ['patches 0'])

    def test_a_full_drive_or_a_power_cut_while_patching(self):
        self.two_patches()
        for packed in (False, True):
            if packed:
                self.pack()
            before = self.tree(self.folder)
            with self.subTest(packed=packed):
                self.assertIn('after 2', self.patches('0', '11', RECOMP_FULL='100000')[5])
                self.assertEqual(self.tree(self.folder), before)
        for cut in range(1, 60):        # (in the image)
            for name, data in before.items():
                (self.folder / name).write_bytes(data)
            (self.folder / 'proteus-patches.txt').unlink(missing_ok=True)
            lines = self.patches('0', '11', RECOMP_CUT_WRITE=str(cut))
            self.assertIn(images.files_of(self.pieces())['default.xbe'], (bytes(self.game), bytes(self.patched)))
            self.patches('0', '00')     # and out again, whatever got in
            self.assertEqual(images.files_of(self.pieces())['default.xbe'], bytes(self.game))
            if len(lines) == 8:
                break
        self.assertGreater(cut, 8)
        self.assertEqual(len(lines), 8)

    def test_patched_without_its_note(self):
        self.two_patches()
        self.patches('0', '11')
        (self.folder / 'proteus-patches.txt').unlink()
        self.assertIn('on 1 changed 1', self.patches('0')[2])
        self.patches('0', '00')
        self.assertEqual(self.files(), ['default.xbe'])
        self.assertEqual(self.content('default.xbe'), self.game)

    def test_remembers_the_games_with_patches(self):
        self.two_patches()
        self.put_game(self.drive / 'Games' / 'Other', xbe(9000, 3, 0x11111111))     # nothing for that one
        env = dict(PATCHES_LIST=str(self.root / 'list.txt'))
        first = self.patches(**env)
        self.assertEqual(len(first), 2)
        self.assertEqual(self.patches(**env), [first[0], 'recalled', *first[1:]])
        self.put_patches(self.jmp([('x', '00', '01')]))     # other patches: look again
        self.assertNotIn('recalled', self.patches(**env))
        (self.folder / 'default.xbe').unlink()
        self.assertEqual(self.patches(**env), ['patches 1', 'recalled'])

    # ---------- disc images

    def pack(self, game=None, stub=TITLE, start=0, cuts=(), kind='cci', name='A Game (USA)', change=lambda data: data):
        """Instead of the normal folder: an image, and the small xbe that starts it."""
        rng = random.Random(6)
        self.inside = {'default.xbe': bytes(game or self.game), 'empty.bin': b'', 'text.txt': b'hello ' * 5000,
                       'noise.bin': rng.randbytes(200_001), 'nothing here': {},
                       'levels': {f'level {i}.pak': rng.randbytes(i * 37) for i in range(150)},
                       'deep': {'deeper': {'one.bin': b'1' * 2048, 'Two.bin': b'2' * 2049}}}
        data = images.iso(self.inside, start)
        pieces = images.parts(data, *cuts)
        for old in self.folder.iterdir():
            old.unlink()
        for index, piece in enumerate(pieces):
            number = f'.{index + 1}' if len(pieces) > 1 else ''
            piece = images.cci(piece) if kind == 'cci' else piece
            (self.folder / f'{name}{number}.{kind}').write_bytes(change(piece))
        if stub is not None:
            (self.folder / 'default.xbe').write_bytes(xbe(6000, 8, stub))

    def tree(self, folder):
        return {one.name: self.tree(one) if one.is_dir() else one.read_bytes() for one in folder.iterdir()}

    def unpack(self, **env):
        return self.run_cli('unpack', str(self.drive / 'Games'), **env)

    def test_unpack_and_build(self):
        ways = [dict(), dict(kind='iso'), dict(cuts=(41, 200)), dict(cuts=(33, 100), kind='iso'), dict(stub=None)]
        for way in ways:
            with self.subTest(**way):
                self.pack(**way)
                before = self.tree(self.folder)
                out = self.drive / 'Games' / 'A Game Unpacked'
                lines = self.unpack()
                self.assertEqual(lines[1], f'retail|A Game|0|{self.folder}')
                self.assertRegex(lines[2], f'unpack 0 retail {out} [0-9]+$')
                self.assertGreater(int(lines[2].split()[-1]), sum(len(one) for one in self.inside.values()))
                self.assertEqual(self.tree(out), self.inside)
                self.assertEqual(self.tree(self.folder), before)
                # now it is a normal game, and the image is still one too
                self.assertEqual(sorted(self.run_cli()[1:]), sorted(f'retail|A Game|0|{one}' for one in (out, self.folder)))
                self.assertEqual(self.run_cli('build').count('build 0 ready'), 2)
                self.assertEqual((out / 'online.xbe').read_bytes(), self.custom)
                subprocess.run(['rm', '-r', out], check=True)

    def test_a_copy_of_the_whole_disc(self):
        self.pack(kind='iso', start=0x30600)
        self.assertIn('unpack 0 retail', self.unpack()[2])
        self.assertEqual(self.tree(self.drive / 'Games' / 'A Game Unpacked'), self.inside)

    # ---------- another default.xbe inside an image

    def pieces(self):
        return [one.read_bytes() for one in sorted(self.folder.iterdir()) if one.suffix != '.xbe']

    def assertInside(self, xbe, start=0):
        self.assertEqual(images.files_of(self.pieces(), start), {**self.inside, 'default.xbe': bytes(xbe)})

    WAYS = [dict(), dict(kind='iso'), dict(cuts=(41, 200)), dict(cuts=(33, 100), kind='iso'), dict(stub=None),
            dict(kind='iso', start=0x30600)]

    def test_set_up_inside_an_image(self):
        for way in self.WAYS:
            with self.subTest(**way):
                start = way.get('start', 0)
                self.pack(**way)
                before, names = self.tree(self.folder), self.files()
                self.assertEqual(self.run_cli()[1:], [f'retail|A Game|0|{self.folder}'])
                self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
                self.assertInside(self.game, start)
                self.assertEqual(self.files(), names)
                self.assertEqual(self.run_cli('off')[2], 'off 0 ready')
                self.assertEqual(self.run_cli('on')[1:], [f'ready|A Game|0|{self.folder}', 'on 0 ready on'])
                self.assertInside(self.custom, start)
                self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
                self.assertEqual(self.run_cli('off')[2], 'off 0 ready')
                self.assertInside(self.game, start)
                self.assertEqual(self.run_cli('on')[2], 'on 0 ready on')
                self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
                self.assertEqual(self.tree(self.folder), before)

    def test_only_a_few_bytes_of_what_was_there_change(self):
        self.pack()
        before = self.pieces()[0]
        self.run_cli('build')
        after = self.pieces()[0]
        self.assertLess(sum(a != b for a, b in zip(before, after)), 25)
        self.assertEqual(before[32:], after[32:len(before)])
        self.run_cli('on')
        self.assertLess(sum(a != b for a, b in zip(before, self.pieces()[0])), 100)

    def test_update_inside_an_image(self):
        better = custom_of(self.game, 200_000)
        for on in (False, True):
            with self.subTest(on=on):
                self.put_recomp([make_patch.make(self.game, self.custom)])
                self.pack()
                before = self.tree(self.folder)
                self.run_cli('build')
                self.run_cli('on' if on else 'off')
                self.put_recomp([make_patch.make(self.game, better)])
                self.assertEqual(self.run_cli('build')[1:], [f'old|A Game|0|{self.folder}', 'build 0 ready'])
                self.assertInside(better if on else self.game)
                self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
                self.assertEqual(self.tree(self.folder), before)

    def test_two_recomps_inside_one_image(self):
        second = custom_of(self.game, 1234)
        self.pack()
        before = self.tree(self.folder)
        self.run_cli('build')
        self.run_cli('on')
        self.put_recomp([make_patch.make(self.game, second)], name='zzz', file='zzz.xbe')
        self.assertEqual(sorted(line.split('|')[0] for line in self.run_cli()[1:]), ['ready', 'retail'])
        self.assertIn('remove 0 retail', self.run_cli('remove'))      # only the one that is in it
        self.assertEqual(self.tree(self.folder), before)

    def test_a_complete_xbe_inside_an_image(self):
        whole = bytes(xbe(90_001, 5))
        self.put_whole(whole)
        self.pack(game=xbe(300_000, 77))
        before = self.tree(self.folder)
        self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
        self.run_cli('on')
        self.assertInside(whole)
        self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
        self.assertEqual(self.tree(self.folder), before)

    def test_a_smaller_one_inside_an_image(self):
        self.put_recomp([make_patch.make(self.game, self.game[:200_000])])
        self.pack()
        self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
        self.run_cli('on')
        self.assertInside(self.game[:200_000])

    def test_a_full_drive_while_growing(self):
        for way in (dict(), dict(kind='iso'), dict(cuts=(41, 200))):
            self.pack(**way)
            before = self.tree(self.folder)
            for full in ('0', '3000', '9000', '100000', '376000'):
                with self.subTest(full=full, **way):
                    self.assertEqual(self.run_cli('build', RECOMP_FULL=full)[2], 'build 2 retail')
                    self.assertEqual(self.tree(self.folder), before)

    def cut_everywhere(self, word, way, both):
        """The power goes out at every change of a file. What is there is a game, and removing it gives the old one back."""
        made = self.tree(self.folder)
        for cut in range(1, 100):
            for name, data in made.items():
                (self.folder / name).write_bytes(data)
            lines = self.run_cli(word, RECOMP_CUT_WRITE=str(cut))
            now = images.files_of(self.pieces())
            self.assertIn(now['default.xbe'], both)
            self.assertEqual({**now, 'default.xbe': b''}, {**self.inside, 'default.xbe': b''})
            self.assertRegex(self.run_cli()[1], '^(retail|ready)')
            self.assertEqual(self.run_cli('build')[2], 'build 0 ready')
            self.assertEqual(self.run_cli('remove')[2], 'remove 1 retail')
            after = self.tree(self.folder)
            for name, data in after.items():    # (an .iso does not say how long it was: it can keep useless bytes)
                if name != 'default.xbe' and way.get('kind') != 'iso':
                    self.assertLess(len(data) - len(self.before[name]), 2048)
                after[name] = data[:len(self.before[name])]
            self.assertEqual(after, self.before)
            if len(lines) == 3:
                return cut
        self.fail('it never got to the end')

    def test_a_power_cut_while_growing(self):
        for way in (dict(), dict(kind='iso'), dict(cuts=(41, 200))):
            with self.subTest(**way):
                self.pack(**way)
                self.before = self.tree(self.folder)
                self.assertGreater(self.cut_everywhere('build', way, [bytes(self.game)]), 8)

    def test_a_power_cut_while_switching_or_removing_in_an_image(self):
        both = [bytes(self.game), bytes(self.custom)]
        for way in (dict(), dict(kind='iso'), dict(cuts=(41, 200))):
            with self.subTest(**way):
                self.pack(**way)
                self.before = self.tree(self.folder)
                self.run_cli('build')
                self.assertGreater(self.cut_everywhere('on', way, both), 1)
                self.run_cli('build')
                self.run_cli('on')
                self.assertGreater(self.cut_everywhere('remove', way, both), 2)

    def test_an_image_that_cannot_grow(self):
        self.pack(kind='iso')
        with open(self.folder / 'A Game (USA).iso', 'r+b') as image:
            image.truncate(0xFFFF0000 - 100_000)
        self.assertEqual(self.run_cli()[1:], [f'packed|A Game|0|{self.folder}'])
        self.assertEqual(self.run_cli('build')[2], 'build 2 packed')
        self.put_game(self.drive / 'Games' / 'Unpacked', self.game)     # then the image is of no use
        self.assertEqual(self.run_cli()[1:], [f'retail|A Game|0|{self.drive / "Games" / "Unpacked"}'])
        (self.drive / 'Games' / 'Unpacked' / 'default.xbe').unlink()
        self.assertEqual((self.folder / 'A Game (USA).iso').stat().st_size, 0xFFFF0000 - 100_000)
        self.assertEqual(self.run_cli('remove')[2], 'remove 0 packed')

    def test_a_note_that_is_not_right(self):
        self.pack()
        self.run_cli('build')
        path = self.folder / 'A Game (USA).cci'
        good = path.read_bytes()
        note = good.index(b'PROTEUS1')
        rng = random.Random(3)
        for at in [note + rng.randrange(6144) for _ in range(12)] + [len(good) - 1 - rng.randrange(5, 16) for _ in range(4)]:
            bad = bytearray(good)
            bad[at] ^= 1 << rng.randrange(8)
            path.write_bytes(bad)
            self.run_cli()
            for word in ('off', 'remove'):      # never cuts anything by a note it cannot trust
                self.run_cli(word)
                self.assertInside(self.game)

    def test_quick_goes_by_the_small_xbe(self):
        self.pack(stub=0x12345678)
        self.assertEqual(self.run_cli(), ['recomps 1 bad 0'])
        self.assertEqual(self.run_cli(RECOMP_THOROUGH='1')[1:], [f'retail|A Game|0|{self.folder}'])
        self.pack(stub=0)       # some of these do not say
        self.assertEqual(self.run_cli()[1:], [f'retail|A Game|0|{self.folder}'])

    def test_another_version_in_an_image(self):
        self.pack(game=xbe(300_000, 77))
        self.assertEqual(self.run_cli()[1:], [f'unknown|A Game|-1|{self.folder}'])
        self.pack(game=xbe(300_000, 77, 0x12345678))
        self.assertEqual(self.run_cli()[1:], [])

    def test_a_full_drive_while_unpacking(self):
        self.pack()
        for full in ('0', '250000', '700000', '900000'):
            before = self.tree(self.drive)
            self.assertIn('unpack 2 retail', self.unpack(RECOMP_FULL=full)[2])
            self.assertEqual(self.tree(self.drive), before)

    def test_never_unpacks_over_a_game(self):
        self.pack()
        self.put_game(self.drive / 'Games' / 'A Game Unpacked', xbe(5000, 3, 0x11111111))
        before = self.tree(self.drive)
        self.assertIn('unpack 2 retail', self.unpack()[2])
        self.assertEqual(self.tree(self.drive), before)

    def test_a_missing_part(self):
        self.pack(cuts=(100, 200))
        (self.folder / 'A Game (USA).3.cci').unlink()
        before = self.tree(self.drive)
        for line in self.unpack()[2:]:
            self.assertIn('unpack 5 retail', line)
        self.assertEqual(self.tree(self.drive), before)

    def test_broken_images(self):
        rng = random.Random(12)

        def flip(where):
            def change(data):
                data = bytearray(data)
                for at in where(len(data)):
                    data[at] ^= 1 << rng.randrange(8)
                return bytes(data)
            return change
        changes = [lambda data: data[:-1], lambda data: data[:20], lambda data: data[:len(data) // 2]]
        for _ in range(12):
            changes.append(flip(lambda size: [rng.randrange(4, 32)]))
            changes.append(flip(lambda size: [size - 1 - rng.randrange(3000)]))
            changes.append(flip(lambda size: [rng.randrange(32, size) for _ in range(5)]))
        for change in changes:
            self.pack(change=change)
            before = self.tree(self.drive)
            for line in self.unpack()[2:]:
                self.assertRegex(line, 'unpack [05] ')
                if 'unpack 5' in line:
                    self.assertEqual(self.tree(self.drive), before)
            out = self.drive / 'Games' / 'A Game Unpacked'
            if out.exists():
                subprocess.run(['rm', '-r', out], check=True)

    def test_broken_folder_tables(self):
        """Loops, names that lead out of the folder, and random damage."""
        self.pack(kind='iso')
        path = self.folder / 'A Game (USA).iso'
        good = path.read_bytes()
        root, size = struct.unpack_from('<II', good, 32 * 2048 + 20)
        at = root * 2048
        broken = []
        for name in (b'../../x', b'..', b'a\\b', b'c:d', b'x\0y'):
            data = bytearray(good)
            data[at + 13] = len(name)
            data[at + 14:at + 14 + len(name)] = name
            broken.append(data)
        loop = bytearray(good)
        struct.pack_into('<H', loop, at, struct.unpack_from('<H', good, at + 2)[0])
        broken.append(loop)
        rng = random.Random(13)
        for _ in range(40):
            data = bytearray(good)
            data[at + rng.randrange(170)] = rng.randrange(256)
            broken.append(data)
        for data in broken:
            path.write_bytes(data)
            self.unpack()
            self.assertEqual({one.name for one in self.root.iterdir()}, {'drive', 'recomps'})
            self.assertEqual({one.name for one in self.drive.iterdir()}, {'Games'})
            self.assertLessEqual({one.name for one in (self.drive / 'Games').iterdir()}, {'A Game', 'A Game Unpacked'})
            out = self.drive / 'Games' / 'A Game Unpacked'
            if out.exists():
                subprocess.run(['rm', '-r', out], check=True)

    # ---------- the list of what it found

    def test_remembers_what_it_found(self):
        where = {'RECOMP_LIST': str(self.root / 'found.txt')}
        self.put_game(self.drive / 'second', self.game)
        first = self.run_cli(**where)
        self.assertEqual(len(first), 3)
        again = self.run_cli(**where)
        self.assertEqual([again[1], again[:1] + again[2:]], ['recalled', first])
        (self.drive / 'second' / 'default.xbe').unlink()
        self.assertEqual(self.run_cli(**where), ['recomps 1 bad 0', 'recalled', f'retail|A Game|0|{self.folder}'])
        # another recomp: it has to look again
        self.put_recomp([make_patch.make(xbe(5000, 3, 0x11111111), xbe(5000, 4))], 'other')
        self.assertNotIn('recalled', self.run_cli(**where))
        for broken in (b'', b'RCF3', b'x' * 20000, (self.root / 'found.txt').read_bytes() + b'no bar\n'):
            (self.root / 'found.txt').write_bytes(broken)
            self.assertNotIn('recalled', self.run_cli(**where))


class Shop(unittest.TestCase):
    """src/shop.c n the part of unzip.c that goes from file to file"""
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'shop'
        subprocess.run(['gcc', '-std=c99', '-D_DEFAULT_SOURCE', '-g', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-o', cls.cli, HERE / 'shop.c', HERE / 'files_posix.c',
                        HERE / '../src/shop.c', HERE / '../src/unzip.c'], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def run_it(self, *words, **env):
        done = subprocess.run([self.cli, *words], capture_output=True, text=True, env={**os.environ, **env}, timeout=60)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.strip('\n')

    def page(self, name, what):
        (self.root / name).write_text(json.dumps(what, ensure_ascii=name.startswith('u')), encoding='utf8')
        return self.root / name

    def zip(self, files, how=zipfile.ZIP_DEFLATED):
        path = self.root / 'it.zip'
        with zipfile.ZipFile(path, 'w', how) as out:
            for name, data in files.items():
                out.writestr(name, data)
        return path

    def inside(self, folder):
        return {one.relative_to(folder).as_posix(): one.read_bytes() for one in folder.rglob('*') if one.is_file()}

    @staticmethod
    def app(number, name, **more):
        return {'id': f'id{number}', 'name': name, 'author': 'somebody', 'category': 'Games', 'description': 'words', 'latest_version': 'v1', **more}

    def test_list(self):
        one = self.page('u1', [self.app(1, 'zebra', description='a "b"\n\n c\\d {[', category='Applications'), self.app(2, 'Caf\u00e9 \u2019n \U0001f600', requires=[{'name': 'x', 'versions': ['}']}])])
        two = self.page('2', [self.app(2, 'twice'), self.app(3, 'B\u00e4r', author='Zebra man'), {'name': 'no id'}, self.app('../x', 'bad'), 7])
        self.assertEqual(self.run_it('list', one, two).split('\n'), ['page 2', 'page 5', "id3|Bar|Zebra man|Games|0|words",
                         "id2|Cafe 'n ?|somebody|Games|0|words", 'id1|zebra|somebody|Applications|0|a "b" c\\d {['])
        self.assertEqual(self.run_it('list', one, two, '-s', 'ZEB').count('|somebody|') + self.run_it('list', one, two, '-s', 'ZEB').count('|Zebra man|'), 2)
        self.assertEqual(len(self.run_it('list', one, two, '-k', '0').split('\n')), 3)
        self.assertEqual(self.run_it('list', self.page('3', {'error': 'no'})), 'page -1')
        self.assertEqual(self.run_it('list', self.page('3', [])), 'page 0')

    def test_list_that_breaks_off(self):
        text = json.dumps([self.app(1, 'one', description='a\u00e9\n'), self.app(2, 'two', requires=[{'name': 'x'}])]).encode()
        for length in range(1, len(text)):
            (self.root / 'cut').write_bytes(text[:length])
            self.assertTrue(self.run_it('list', self.root / 'cut').startswith('page '))

    def versions(self, **more):
        one = {'id': 'ver2', 'version': '2.0', 'release_date': '04-02-2009', 'changelog': 'new\nthings', 'install': None,
               'downloads': [{'type': 'LOCAL_FILE', 'url': 'old.zip', 'sizeBytes': 10}, {'type': 'LOCAL_FILE', 'url': 'it.ZIP', 'sizeBytes': 2700000000},
                             {'type': 'EXTERNAL_URL', 'url': 'https://a/b.zip', 'sizeBytes': 4000000000}]}
        return {'id': 'app1', 'versions': [{**one, **more.pop('version', {})}, {'id': 'ver1'}], **more}

    def test_one(self):
        ask = lambda what, kind='Games': self.run_it('one', self.page('v', what), kind).split('|')
        self.assertEqual(ask(self.versions(requires=[{'name': 'Halo', 'versions': 'US'}, {'name': 'B'}], resources={'url': '/api/resources/app1', 'sizeBytes': 5})),
                         ['1', 'app1', 'ver2', '2.0', '04-02-2009', '1', '2700000000', 'Halo (US), B', '/api/resources/app1', '', 'new things'])
        self.assertEqual(ask(self.versions(resources={'url': 'https://elsewhere/x', 'sizeBytes': 5}))[8], '')
        self.assertEqual(ask(self.versions(resources=None))[8:10], ['', ''])
        self.assertIn('modchip', ask(self.versions(), 'Firmware')[9])
        self.assertIn('another game', ask(self.versions(version={'install': {'game': 'tsfp'}}))[9])
        self.assertIn('no .zip', ask(self.versions(version={'downloads': []}))[9])
        self.assertEqual(ask({'id': 'app1', 'versions': []})[0], '0')
        self.assertEqual(ask(self.versions(version={'id': '../../x'}))[0], '0')

    def test_put(self):
        noise = bytes(random.Random(1).randrange(256) for _ in range(150_000))
        long = (b'abc' * 30_000 + noise + b'\0' * 200_000) * 2
        files = {'default.xbe': b'XBEH' * 9000, 'data/one.bin': long, 'data/deep/er/x': b'', 'data/noise': noise, 'media/game.xbe': b'another'}
        for name, how in (('packed', zipfile.ZIP_DEFLATED), ('stored', zipfile.ZIP_STORED)):
            for front in ('', 'A Wrapper v1/'):
                folder = self.root / 'Games' / (name + str(len(front)))
                put = self.zip({**{front + file: data for file, data in files.items()}, **({'readme.txt': 'outside'} if front else {})}, how)
                self.assertEqual(self.run_it('put', put, folder), 'good 5 0 0')
                self.assertEqual(self.inside(folder), files)

    def test_put_all_kinds_of_deflate(self):
        import zlib
        data = b''.join(bytes([i * i % 251]) * (i % 300) for i in range(2000))
        for level in (0, 1, 9):
            for strategy in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_HUFFMAN_ONLY, zlib.Z_RLE):
                path = self.zip({'default.xbe': b'x'})
                real = zlib.compressobj
                with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as out:
                    zipfile.zlib.compressobj = lambda *_: real(level, zlib.DEFLATED, -15, 8, strategy)
                    try:
                        out.writestr('default.xbe', data)
                    finally:
                        zipfile.zlib.compressobj = real
                folder = self.root / f'{level}{strategy}'
                self.assertEqual(self.run_it('put', path, folder), 'good 1 0 0')
                self.assertEqual(self.inside(folder), {'default.xbe': data})

    def test_which_program(self):
        folder = self.root / 'x'
        self.assertEqual(self.run_it('put', self.zip({'kobox.xbe': 'k', 'data/a': 'a'}), folder), 'good 2 0 0')
        self.assertEqual(self.inside(folder), {'default.xbe': b'k', 'data/a': b'a'})
        for files, why in (({'a.xbe': '1', 'b.xbe': '2'}, 'more than one'), ({'a.bin': '1'}, 'no program'), ({'default.xbe': ''}, 'no program')):
            self.assertIn(why, self.run_it('put', self.zip(files), self.root / 'y'))
            self.assertFalse((self.root / 'y').exists())
        (self.root / 'it.zip').write_bytes(b'<html>no</html>' * 10)
        self.assertIn('broken', self.run_it('put', self.root / 'it.zip', self.root / 'y'))

    def test_nothing_gets_out(self):
        files = {'default.xbe': 'x', '../up': '1', 'a/../../up': '2', '/root': '3', 'C:\\evil': '4', 'a\\..\\..\\up': '5', 'q?': '6', 'n' * 43: '7', 'ok/' + 'n' * 42: '8', './dot': '9'}
        out = self.run_it('put', self.zip(files), self.root / 'in' / 'x')
        self.assertEqual(out, 'good 2 8 0')
        self.assertEqual(self.inside(self.root), {'it.zip': (self.root / 'it.zip').read_bytes(), 'in/x/default.xbe': b'x', 'in/x/ok/' + 'n' * 42: b'8'})

    def test_broken_or_stopped(self):
        """a new one is gone again, one that was there still starts"""
        whole = self.zip({'default.xbe': 'new', 'a/b/one': bytes(300_000), 'two': os.urandom(200_000)}).read_bytes()
        there = self.root / 'there'
        there.mkdir()
        (there / 'default.xbe').write_text('old')
        bad = bytearray(whole)
        bad[len(whole) - 1000] ^= 1
        for data, env, why in ((bad, {}, 'broke'), (whole, {'RECOMP_FULL': '310000'}, 'broke'), (whole, {'SHOP_STOP': '4'}, 'stopped')):
            (self.root / 'it.zip').write_bytes(data)
            self.assertIn(why, self.run_it('put', self.root / 'it.zip', self.root / 'new', **env))
            self.assertFalse((self.root / 'new').exists())
            self.assertIn(why, self.run_it('put', self.root / 'it.zip', there, 'update', **env))
            self.assertEqual((there / 'default.xbe').read_text(), 'old')
        self.assertIn('already', self.run_it('put', self.root / 'it.zip', there))

    def test_update(self):
        folder = self.root / 'x'
        self.run_it('put', self.zip({'default.xbe': '1', 'set.ini': 'theirs', 'data': 'one'}), folder)
        (folder / 'set.ini').write_text('mine')
        (folder / 'save').write_text('a save')
        self.assertEqual(self.run_it('put', self.zip({'v2/default.xbe': '2', 'v2/set.ini': 'theirs 2', 'v2/data': 'two'}), folder, 'update'), 'good 3 0 0')
        self.assertEqual(self.inside(folder), {'default.xbe': b'2', 'set.ini': b'theirs 2', 'set.ini.old': b'mine', 'data': b'two', 'save': b'a save'})

    def test_extra(self):
        folder = self.root / 'x'
        self.run_it('put', self.zip({'default.xbe': '1'}), folder)
        self.assertTrue(self.run_it('extra', self.zip({'default.tbn': 't', '_resources/default.xml': 'x', '_resources/artwork/fanart.jpg': 'f', 'default.xbe': 'evil', 'data/x': 'no', '_resources/a.xbe': 'no'}), folder).startswith('good'))
        self.assertEqual(self.inside(folder), {'default.xbe': b'1', 'default.tbn': b't', '_resources/default.xml': b'x', '_resources/artwork/fanart.jpg': b'f'})

    def test_records(self):
        records = self.root / 'apps.txt'
        for name in ('a', 'b'):
            (self.root / name).mkdir()
            (self.root / name / 'default.xbe').write_text('x')
        self.assertTrue(self.run_it('where', records, 'id1').startswith('nowhere'))
        self.run_it('record', records, 'id1', 'v0', self.root / 'a')
        self.run_it('record', records, 'id2', 'v1', self.root / 'b')
        self.run_it('record', records, 'id3', 'v1', self.root / 'gone')
        page = self.page('1', [self.app(1, 'a'), self.app(2, 'b'), self.app(3, 'c')])
        here = lambda: [line.split('|')[4] for line in self.run_it('list', page, '-r', records).split('\n')[1:]]
        self.assertEqual(here(), ['2', '1', '0'])
        self.assertEqual(len(self.run_it('list', page, '-r', records, '-k', '-2').split('\n')), 3)
        self.run_it('record', records, 'id1', 'v1', self.root / 'a')
        self.assertEqual(here(), ['1', '1', '0'])
        self.assertEqual(records.read_text().count('id1'), 1)
        self.assertTrue(self.run_it('where', records, 'id1').startswith(str(self.root / 'a')))

    def test_folder(self):
        ask = lambda name: self.run_it('folder', self.root, name).rsplit(' ', 3)[0].replace(str(self.root) + '/', '')
        self.assertEqual(ask('Quake 3: Arena'), 'Quake 3 Arena')
        self.assertEqual(ask('What?..'), 'What')
        self.assertEqual(ask('../..'), 'none')
        (self.root / 'Game').mkdir()
        self.assertEqual(ask('Game'), 'Game 2')
        self.assertLessEqual(len(ask('x' * 80)), 42)


def build_c(to, *sources, std=True):
    """a test program w everything checked while it runs"""
    subprocess.run(['gcc', *(['-std=c99'] if std else []), '-D_DEFAULT_SOURCE', '-g', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-o', to, *(HERE / one for one in sources)], check=True)


class Xmv(unittest.TestCase):
    """src/xmv: pattern.xmv is made by us, n what comes out of it is what ffmpeg makes of it"""
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'xmv'
        build_c(cls.cli, 'xmv.c', *sorted((HERE / '../src/xmv').glob('*.c')), std=False)
        cls.data = (HERE / 'pattern.xmv').read_bytes()

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    def play(self, data, good=True):
        it, out = Path(self.built.name) / 'it.xmv', Path(self.built.name) / 'out'
        it.write_bytes(data)
        done = subprocess.run([self.cli, it, out], capture_output=True, text=True, timeout=60)
        self.assertEqual(done.stderr, '')
        self.assertIn(done.returncode, [0] if good else [0, 1])
        return done.stdout, out

    def test_pictures_and_sound(self):
        said, out = self.play(self.data)
        self.assertIn('96x64 24 pictures 0 bad end 0 sound 22050', said)
        self.assertEqual(zlib.crc32(out.read_bytes()), 0xbb6adf7f)
        self.assertEqual(zlib.crc32(Path(f'{out}.pcm').read_bytes()), 0x7a265ba6)

    def test_broken(self):
        luck = random.Random(4)
        for turn in range(150):
            data = bytearray(self.data)
            for _ in range(luck.choice([1, 4, 60])):
                data[luck.randrange(luck.choice([80, 16000]))] = luck.randrange(256)
            self.play(bytes(data[:luck.randrange(100, len(data))] if turn % 3 == 0 else data), good=False)


class Films(unittest.TestCase):
    """src/films.c: which video is for which game"""
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'films'
        build_c(cls.cli, 'films.c', 'files_posix.c', '../src/films.c', '../src/library.c')

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def film(self, place, starts=None, name='FolderArt.xmv'):
        folder = self.root / 'media' / place
        folder.mkdir(parents=True)
        (folder / name).write_bytes(b'x')
        if starts:
            (folder / 'default.cfg').write_bytes(starts.encode())
        return str(folder / name)

    def ask(self, *folders, look=True):
        done = subprocess.run([self.cli, self.root / 'media' if look else '-', self.root / 'list'], input=''.join(f'{kind} {folder}\n' for kind, folder in folders),
                              capture_output=True, text=True, timeout=60)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.split('\n')[:-1]

    def test_which(self):
        link = self.film('Xbox/All Games/Something Else', 'G:/Games/Carve (Usa-Pal)/Default.xbe\r\n')
        name = self.film('Xbox/All Games/Halo - Combat Evolved', name='folderart.XMV')
        mame = self.film('Mame')
        beat = self.film('OpenBOR/Alien Vs Predator')
        self.film('Xbox/Nothing', name='other.txt')
        said = self.ask((0, 'g:/games/CARVE (usa-pal)'), (0, 'E:/Games/halo combat evolved (Pal)'), (1, 'F:/Emulators/Mame'), (0, 'F:/Games/Mame'),
                        (3, 'F:/OpenBOR/XBOX_XBOR_AlienVsPredator'), (0, 'G:/Games/Halo 2'), (0, 'G:/Games/Nothing'))
        self.assertEqual(said, ['1 4', link, name, mame, '-', beat, '-', '-'])
        # the list alone says the same
        self.assertEqual(self.ask((0, 'E:/Games/halo combat evolved (Pal)'), look=False), ['1 4', name])

    def test_next_to_the_game_first(self):
        self.film('Xbox/Carve')
        game = self.root / 'Carve'
        game.mkdir()
        (game / 'FolderArt.xmv').write_bytes(b'x')
        self.assertEqual(self.ask((0, game))[1], str(game / 'FolderArt.xmv'))

    def test_broken_list(self):
        self.film('Xbox/Carve')
        self.ask()
        whole = (self.root / 'list').read_bytes()
        for size in range(len(whole) - 1):
            (self.root / 'list').write_bytes(whole[:size])
            if size % 7 == 0 or size > len(whole) - 6:
                self.assertEqual(self.ask(look=False), ['0 0'])


class Artwork(unittest.TestCase):
    """src/artwork.c: which pack is for which game, n putting it there"""
    LIST = ('Artwork Total = 9\r\n4d530004|ntsc\\halo - combat evolved\r\n4d530004|pal\\halo - combat evolved\r\n43430016|ntsc\\darkwatch\r\n'
            '45410010|ntsc\\lord of the rings - the two towers\r\n55530001|ntsc\\one thing\r\n55530001|ntsc\\another thing\r\n'
            "ffff051f|homebrew\\blobwarsx\r\nn/a|homebrew\\jump 'n bump & more\r\nn/a|other\\mame\r\n46490002|ntsc\\futurama\r\n41410001|ntsc\\..\\out\r\n")

    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'artwork'
        build_c(cls.cli, 'artwork.c', 'files_posix.c', '../src/artwork.c', '../src/library.c', '../src/shop.c', '../src/unzip.c')

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def run_it(self, *words, says=''):
        done = subprocess.run([self.cli, *words], input=says, capture_output=True, text=True, timeout=60)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.split('\n')[:-1]

    def find(self, *games):
        (self.root / 'list').write_text(self.LIST, newline='')
        site = 'https://www.xbmc4gamers.co.uk/xbox/artwork/'
        said = self.run_it('find', self.root / 'list', says=''.join('|'.join(game) + '\n' for game in games))
        self.assertEqual(said[0], '10')
        return [one.replace(site, '').replace('/_resources.zip', '') for one in said[1:]]

    def test_which(self):
        self.assertEqual(self.find(
            ('4d530004', 'Halo - Combat Evolved (Usa)', 'Halo'), ('4d530004', 'Halo - Combat Evolved (Pal)', 'Halo'),
            # its name is short, but nobody else has that id
            ('45410010', 'The Lord Of The Rings - T.T.T (Usa)', 'LOTR TTT'),
            # two have it n neither is called like this
            ('55530001', 'Something (Usa)', 'Something'), ('55530001', 'Renamed', 'Another Thing'),
            # a number that anybody takes
            ('ffff051f', 'Xbox_Xbrew_Blobwarsx', 'Blob Wars'), ('ffff051f', 'Xbox_Xbrew_Marblesx', 'MarblesX'),
            ('00000000', 'Jump n Bump More', ''), ('56550008', 'Futurama (Usa)', 'Futurama'), ('00000000', 'Futurama', ''), ('41410001', 'out', 'out')),
            ['ntsc/halo%20-%20combat%20evolved', 'pal/halo%20-%20combat%20evolved', 'ntsc/lord%20of%20the%20rings%20-%20the%20two%20towers', '-',
             'ntsc/another%20thing', 'homebrew/blobwarsx', '-', 'homebrew/jump%20%27n%20bump%20%26%20more', 'ntsc/futurama', '-', '-'])

    def zip(self, files):
        with zipfile.ZipFile(self.root / 'it.zip', 'w', zipfile.ZIP_DEFLATED) as out:
            for name, data in files.items():
                out.writestr(name, data)
        return self.root / 'it.zip'

    def test_put(self):
        game = self.root / 'game'
        game.mkdir()
        (game / 'default.xbe').write_bytes(b'mine')
        (game / '_art.tmp').mkdir()
        (game / '_art.tmp' / 'left').write_bytes(b'over')
        self.assertEqual(self.run_it('missing', game), ['1'])
        pack = self.zip({'_resources/artwork/poster.jpg': b'box', '_resources/default.xml': b'words', 'default.xbe': b'bad', '../out.txt': b'bad'})
        self.assertEqual(self.run_it('put', pack, game), ['ok'])
        self.assertEqual({one.relative_to(self.root).as_posix() for one in self.root.rglob('*') if one.is_file()},
                         {'it.zip', 'game/default.xbe', 'game/_resources/artwork/poster.jpg', 'game/_resources/default.xml'})
        self.assertEqual((game / 'default.xbe').read_bytes(), b'mine')
        self.assertEqual(self.run_it('missing', game), ['0'])
        # what is there stays how it is
        again = self.zip({'_resources/artwork/poster.jpg': b'another'})
        self.assertEqual(self.run_it('put', again, game), ['could not put it there'])
        self.assertEqual((game / '_resources/artwork/poster.jpg').read_bytes(), b'box')
        self.assertFalse((game / '_art.tmp').exists())

    def test_broken_pack(self):
        game = self.root / 'game'
        game.mkdir()
        pack = self.zip({'_resources/artwork/poster.jpg': os.urandom(5000), '_resources/default.xml': b'words'})
        pack.write_bytes(pack.read_bytes()[:3000])
        self.assertNotEqual(self.run_it('put', pack, game), ['ok'])
        self.assertEqual(self.run_it('put', self.zip({'readme.txt': b'hi'}), game), ['there was nothing in it'])
        self.assertEqual(list(game.iterdir()), [])


class Here(unittest.TestCase):
    """src/online/here.c with a store made here: who is in the launcher, their friends and their Discord"""
    SECRET = b'ABCDEFGHJKLMNPQR'

    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'here'
        subprocess.run(['gcc', '-std=c99', '-D_DEFAULT_SOURCE', '-g', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', HERE / '../src', '-o', cls.cli, HERE / 'here.c',
                        HERE / '../src/online/here.c', HERE / '../src/online/monocypher/monocypher.c'], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    def setUp(self):
        self.it = subprocess.Popen([self.cli, 'ABCD', self.SECRET.decode(), 'nomad', '0.9.8'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, encoding='utf8')
        self.addCleanup(self.end)
        self.key = None

    def end(self):
        out, wrong = self.it.communicate()
        self.assertEqual((self.it.returncode, wrong), (0, ''))

    @staticmethod
    def seal(*parts):
        return hashlib.blake2b(b''.join(one if isinstance(one, bytes) else one.encode() for one in parts)).hexdigest()[:64]

    def say(self, line):
        self.it.stdin.write(line + '\n')
        self.it.stdin.flush()

    def ask(self, *orders):
        for one in orders:
            self.say(one)
        self.say('ask')
        path, _, text = self.it.stdout.readline().rstrip('\n').partition(' ')
        return path, text.replace('|', '\n')

    def answer(self, status, text):
        self.say(f'{status} ' + text.replace('\n', '|'))
        line = self.it.stdout.readline().rstrip('\n')
        found = re.match(r'wait=(.*?) live=(.*?) gone=(.*?) discord=(.*?) shown=(.*?) bot=(.*?) name=(.*?) code=(.*?) words=(.*?) on=(.*?) unread=(.*?) event=(.*?) news=(.*?)((?: friend=.*)?)$', line)
        names = ('wait', 'live', 'gone', 'discord', 'shown', 'bot', 'name', 'code', 'words', 'on', 'unread', 'event', 'news', 'friends')
        return {name: int(one) if re.fullmatch(r'\d+', one) else one for name, one in zip(names, found.groups())}

    def hello(self, *orders):
        path, text = self.ask(*orders)
        self.assertEqual(path, '/api/social/v1/hello')
        line, seal = text.split('\n')[:2]
        words = line.split('\t')
        self.assertEqual((words[0], words[1], words[4], words[5], len(words[2]), len(words[3])), ('hello', 'ABCD', 'nomad', '0.9.8', 32, 64))
        self.assertEqual(seal, 'seal\t' + self.seal('xbhs hello\n', self.SECRET, '\n', line))
        self.key = hashlib.blake2b(b'xbhs social\n' + self.SECRET + b'\n' + words[2].encode() + b'\n' + b'ef' * 16).digest()[:32]
        return self.answer(200, self.sealed('session\t0123456789abcdef\t' + 'ef' * 16 + '\tJos\u00e9\n'))

    def sealed(self, text):
        return text + 'seal\t' + self.seal('xbhs down\n', self.key, text) + '\n'

    def turn(self, *orders):
        """what it asked, without the seal"""
        path, text = self.ask(*orders)
        self.assertEqual(path, '/api/social/v1/turn')
        body, _, seal = text.rpartition('seal\t')
        self.assertEqual(seal.strip(), self.seal('xbhs up\n', self.key, body))
        return body.split('\n')[:-1]

    def told(self, number, *lines):
        return self.answer(200, self.sealed('\n'.join([f'ok\t{number}', *lines]) + '\n'))

    def test_here(self):
        got = self.hello()
        self.assertEqual((got['wait'], got['live']), (0, 1))
        self.assertEqual(self.turn(), ['0123456789abcdef\t1', 'at\tmenu\t\t0', 'mail', 'discord'])
        got = self.told(1, 'discord\tlinked\tann.d\t1', 'unread\t3', 'something\tnew', 'event\te1\tfight night\t120\tHalo DX',
                        'friend\tbob\t2\tHalo DX\tlobby\tCo-op\t1\t' + 'ab' * 32, 'friend\tcat\t2\tProteus Nomad\tmenu\t\t0\t' + 'ab' * 32, 'friend\tdan\t0')
        self.assertEqual((got['wait'], got['discord'], got['shown'], got['name'], got['on'], got['unread']), (30, 5, 2, 'ann.d', 2, 3))
        self.assertEqual(got['friends'], ' friend=bob/Halo DX/Co-op/1 friend=cat/Proteus Nomad//0')
        self.assertEqual(got['news'], 'bob has a room open in Halo DX')
        self.assertEqual(got['event'], 'fight night/Halo DX/120')
        # the same again is no news. When he closes it and opens another one it is
        room = 'friend\tbob\t2\tHalo DX\tlobby\tCo-op\t%d\t' + 'ab' * 32
        for number, (open_, news) in enumerate(((1, ''), (0, ''), (1, 'bob has a room open in Halo DX')), 2):
            self.turn()
            self.assertEqual(self.told(number, room % open_)['news'], news)

    def test_news_one_at_a_time(self):
        self.hello()
        lines = ['note\t7\tbob\ttext\thi there', 'note\t9\tcat\tvoice\t4', 'event\te1\tfight night\t0\tHalo DX', 'friend\tbob\t2\tHalo DX\tlobby\t\t1\tk', 'friend\tcat\t2\tHalo DX\tlobby\t\t1\tk']
        heard = []
        for number in range(1, 7):
            self.turn()
            heard.append(self.told(number, *lines)['news'])
        self.assertEqual(heard, ['bob has a room open in Halo DX', 'cat has a room open in Halo DX', 'on now: fight night', 'cat sent u a voice message', '', ''])
        self.turn()
        long = self.told(7, 'note\t10\tbob\ttext\t' + '\u00e9' * 120)['news']
        self.assertEqual((long[:5], len(long.encode()) <= 109, set(long[5:])), ('bob: ', True, {'\u00e9'}))

    def test_discord(self):
        self.hello()
        self.assertEqual(self.turn('start')[-1], 'discord\tstart')
        # no answer: the same number says the same, also when there is something else to do by now
        self.assertEqual(self.answer(0, '')['wait'], 5)
        again = self.turn('stop')
        self.assertEqual((again[0][-2:], again[-1]), ('\t1', 'discord\tstart'))
        got = self.told(1, 'discord\tbusy')
        self.assertEqual((got['wait'], got['discord']), (0, 3))
        self.assertEqual(self.turn()[-1], 'discord\tstop')
        self.assertEqual(self.told(2, 'discord\tnone')['discord'], 2)
        self.turn()
        got = self.told(3, 'discord\tcode\tweb\tWXYZ-1234')
        self.assertEqual((got['wait'], got['discord'], got['bot'], got['code']), (3, 4, 0, 'WXYZ-1234'))
        self.turn()
        got = self.told(4, 'discord\tcode\tbot\tABCDEF')
        self.assertEqual((got['bot'], got['code']), (1, 'ABCDEF'))
        for number, (words, shown) in enumerate((('linked\tann\t0', 1), ('linked\tann\t2', 3), ('linked\tann\t', 0)), 5):
            self.turn()
            self.assertEqual(self.told(number, 'discord\t' + words)['shown'], shown)
        self.assertEqual(self.turn('hide')[-1], 'discord\tshow\t0')
        self.assertEqual(self.told(8, 'discord\twrong\tNobody typed it')['words'], 'Nobody typed it')
        self.turn()
        self.assertEqual(self.told(9, 'discord\tsomething new')['discord'], 0)

    def test_what_goes_wrong(self):
        self.hello()
        self.turn('start')
        # the store started again: what was on its way goes along with the new session
        got = self.answer(401, 'error\tsession\tSay hello first\n')
        self.assertEqual((got['live'], got['wait']), (0, 5))
        self.hello()
        self.assertEqual(self.turn()[-1], 'discord\tstart')
        # not the store
        for bad in ('ok\t1\n', 'ok\t1\nseal\t' + '0' * 64 + '\n', '', 'seal\t', '<html>' * 50, self.sealed('ok\t7\n')):
            got = self.answer(200, bad)
            self.assertEqual((got['discord'], got['live']), (0, 1))
            self.turn()
        self.assertGreater(got['wait'], 100)
        self.assertEqual(self.told(1)['wait'], 30)
        self.turn()
        self.assertEqual(self.answer(401, 'error\taccount\tThis console is not linked\n'), {**got, 'wait': 600, 'live': 0, 'gone': 1})
        self.ask()
        self.assertEqual(self.answer(404, 'error\tgame\tThe store does not know this game\n')['wait'], 1800)
        self.ask()
        self.assertEqual(self.answer(200, 'session\t0123456789abcdef\t' + 'ef' * 16 + '\tann\nseal\t' + '0' * 64 + '\n')['live'], 0)
        for bad in ('session\t', 'session\t0123', 'session\t' + 'g' * 60):
            self.ask()
            self.assertEqual(self.answer(200, bad)['live'], 0)

    def test_leaving(self):
        self.hello()
        self.turn()
        self.answer(0, '')
        self.assertEqual(self.turn('leave'), ['0123456789abcdef\t2', 'at\tmenu\t\t0', 'mail', 'bye'])
        self.assertEqual(self.told(2)['live'], 0)
        self.assertEqual(self.ask()[0], '/api/social/v1/hello')
        self.answer(0, '')


class Fetching(unittest.TestCase):
    """the downloader, from web servers on this pc"""
    CONFIG = '''[ca]
default_ca = one
[one]
database = index.txt
new_certs_dir = .
rand_serial = yes
default_md = sha256
policy = any
unique_subject = no
[any]
commonName = supplied
[leaf]
subjectAltName = DNS:%s
'''
    P256 = 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256'
    P384 = 'ec', '-pkeyopt', 'ec_paramgen_curve:P-384'
    # name: key, who says so, for which host, from, till
    SITES = {
        'good': (P256, 'root', 'localhost', '20200101000000Z', '20491231235959Z'),
        'rsa': (('rsa:2048',), 'rsaroot', 'localhost', '20200101000000Z', '20491231235959Z'),
        'later': (P384, 'root', 'localhost', '20480101000000Z', '20491231235959Z'),
        'expired': (P256, 'root', 'localhost', '20200101000000Z', '20250101000000Z'),
        'elsewhere': (P256, 'root', 'elsewhere', '20200101000000Z', '20491231235959Z'),
        'unknown': (P256, 'stranger', 'localhost', '20200101000000Z', '20491231235959Z'),
        'liar': (P256, 'liar', 'localhost', '20200101000000Z', '20491231235959Z'),
    }

    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name)
        cls.certificates()
        cls.get = cls.root / 'get'
        strict = ['gcc', '-std=c99', '-D_DEFAULT_SOURCE', '-g', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                  '-fsanitize=address,undefined', '-fno-sanitize-recover=all', f'-DTEST_ROOTS="{(cls.root / "roots.h").as_posix()}"']
        bearssl = HERE / '../src/bearssl'
        theirs = sorted(bearssl.glob('src/*/*.c'))

        def build(source):
            subprocess.run(['gcc', '-g', '-O1', '-fsanitize=address', '-c', source, '-o', cls.root / (source.stem + '.o'),
                            '-I', bearssl / 'src', '-I', bearssl / 'inc'], check=True)

        with ThreadPoolExecutor(os.cpu_count()) as pool:
            list(pool.map(build, theirs))
        subprocess.run([*strict, '-o', cls.get, HERE / 'get.c', HERE / 'files_posix.c', HERE / '../src/fetch.c', HERE / '../src/secure.c',
                        *(cls.root / (source.stem + '.o') for source in theirs)], check=True)

    @classmethod
    def certificates(cls):
        def openssl(*words):
            subprocess.run(['openssl', *words], check=True, capture_output=True, cwd=cls.root)

        (cls.root / 'index.txt').write_text('')
        (cls.root / 'plain.cnf').write_text('[req]\ndistinguished_name = dn\nx509_extensions = ca\n[dn]\n[ca]\nbasicConstraints = critical,CA:TRUE\n')
        # the liar has the name of the root, not its key
        for name, key, title in (('root', cls.P384, 'Test Root'), ('rsaroot', ('rsa:2048',), 'Test Root RSA'),
                                 ('stranger', cls.P256, 'Stranger'), ('liar', cls.P384, 'Test Root')):
            openssl('req', '-x509', '-config', 'plain.cnf', '-newkey', *key, '-nodes', '-subj', f'/CN={title}', '-days', '9000',
                    '-keyout', f'{name}.key', '-out', f'{name}.crt')
        for name, (key, by, host, start, end) in cls.SITES.items():
            (cls.root / f'{name}.cnf').write_text(cls.CONFIG % host)
            openssl('req', '-new', '-config', 'plain.cnf', '-newkey', *key, '-nodes', '-subj', f'/CN={host}', '-keyout', f'{name}.key.pem', '-out', f'{name}.csr')
            openssl('ca', '-batch', '-notext', '-config', f'{name}.cnf', '-extensions', 'leaf', '-cert', f'{by}.crt', '-keyfile', f'{by}.key',
                    '-in', f'{name}.csr', '-out', f'{name}.pem', '-startdate', start, '-enddate', end)
        (cls.root / 'known.crt').write_text((cls.root / 'root.crt').read_text() + (cls.root / 'rsaroot.crt').read_text())
        subprocess.run([sys.executable, HERE.parent / 'tools' / 'roots.py', cls.root / 'known.crt', cls.root / 'roots.h', 'Test Root', 'Test Root RSA'], check=True)

    def site(self, name=None, change=None):
        """starts one, https with the certificate of that name. Its port"""
        body, asked, ports = self.body, self.asked, self.ports

        class Site(BaseHTTPRequestHandler):
            def do_GET(self):
                asked.append(self.path)
                kind = self.path.split('?')[0]
                head, data, status = {}, body, 200
                if kind.startswith('/move'):
                    status, data = 302, b''
                    head['Location'] = {'/move/1': '/file', '/move/long': '/file?' + 'x' * 1200, '/move/2': f'http://x:{ports["http"]}/file', '/move/loop': '/move/loop',
                                        '/move/https': f'https://localhost:{ports.get("https")}/file', '/move/away': 'ftp://x/'}.get(kind, '')
                if kind == '/gone':
                    status = 404
                if kind == '/page':
                    data = b'<!DOCTYPE html><html>hello</html>'
                if kind == '/page/2':
                    head['Content-Type'] = 'text/html; charset=utf-8'
                if kind.startswith('/chunks'):
                    head['Transfer-Encoding'] = 'gzip' if kind == '/chunks/zip' else 'chunked'
                    data, rest = b'', body
                    for size in itertools.cycle((1, 15, 16, 4097, 40_000)):
                        data += b'%X%s\r\n%s\r\n' % (len(rest[:size]), b';some=thing' if size == 15 else b'', rest[:size])
                        rest = rest[size:]
                        if not rest:
                            break
                    data += b'0\r\n\r\n'
                    # (what github does: less than all of it, and a proper goodbye)
                    data = {'/chunks/cut': data[:-9000], '/chunks/noend': data[:-5], '/chunks/none': b'0\r\n\r\n', '/chunks/bad': b'hello\r\n' + data,
                            '/chunks/long': b'123456789\r\n' + data}.get(kind, data)
                if kind == '/longhead':
                    head['Set-Cookie'] = 'x' * 12000
                self.send_response(status)
                for key, value in head.items():
                    self.send_header(key, value)
                if kind not in ('/nosize', '/cut') and not kind.startswith('/chunks'):
                    self.send_header('Content-Length', str(len(data) + (5 if kind == '/short' else 0)))
                self.end_headers()
                self.wfile.write(data)
                if name and (kind == '/nosize' or kind.startswith('/chunks')):
                    try:
                        self.connection.unwrap()
                    except OSError:
                        pass

            def log_message(self, *_):
                pass

        server = ThreadingHTTPServer(('127.0.0.1', 0), Site)
        # (it hangs up on them all the time)
        server.handle_error = lambda *_: None
        if name:
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(self.root / f'{name}.pem', self.root / f'{name}.key.pem')
            if change:
                change(context)
            server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        return server.server_port

    def setUp(self):
        self.body, self.asked, self.ports = random.Random(3).randbytes(150_000), [], {}
        self.ports['http'] = self.site()

    def check(self, link, says):
        with self.subTest(link=link):
            to = self.root / 'fetched'
            to.unlink(missing_ok=True)
            done = subprocess.run([self.get, link, to], capture_output=True, text=True, timeout=40)
            self.assertEqual((done.returncode, done.stderr), (0, ''))
            self.assertTrue(done.stdout.startswith(says), done.stdout)
            self.assertEqual(to.read_bytes() if to.exists() else None, self.body if says.startswith('ok') else None)

    BOTH = (('/file', 'ok 100'), ('/a b%20c?x=1', 'ok 100'), ('/move/1', 'ok 100'), ('/move/long', 'ok 100'), ('/longhead', 'ok 100'), ('/move/https', 'ok 100'),
            ('/move/loop', 'it keeps'), ('/move/away', 'thats not a link'), ('/move/none', 'thats not a link'), ('/gone', 'its gone'),
            ('/page', 'thats a web page'), ('/page/2', 'thats a web page'), ('/short', 'it broke off'),
            ('/chunks', 'ok -1'), ('/chunks/zip', 'that site does not say'), ('/chunks/cut', 'it broke off'), ('/chunks/noend', 'it broke off'),
            ('/chunks/none', 'it broke off'), ('/chunks/bad', 'it broke off'), ('/chunks/long', 'it broke off'))

    def test_http(self):
        self.ports['https'] = self.site('good')
        port = self.ports['http']
        for path, says in self.BOTH + (('/move/2', 'ok 100'), ('/nosize', 'that site does not say')):
            self.check(f'http://localhost:{port}{path}', says)
        self.assertIn('/a%20b%20c?x=1', self.asked)
        for link, says in ((f'https://localhost:{port}/file', 'no safe line'), ('http://nobody/', 'could not find'),
                           ('ftp://x/', 'thats not a link'), ('http://a b/', 'thats not a link'), ('http://x:0/', 'thats not a link')):
            self.check(link, says)

    def test_https(self):
        self.ports['https'] = port = self.site('good')
        # (without a size https still knows if it was all of it)
        for path, says in self.BOTH + (('/move/2', 'it wants to go on without'), ('/nosize', 'ok -1'), ('/cut', 'it broke off')):
            self.check(f'https://localhost:{port}{path}', says)

    def test_https_kinds(self):
        for cipher in ('ECDHE+CHACHA20', 'ECDHE+AESGCM+AES128', 'ECDHE+AESGCM+AES256'):
            for name in ('good', 'rsa'):
                with self.subTest(cipher=cipher, name=name):
                    self.check(f'https://localhost:{self.site(name, lambda one, to=cipher: one.set_ciphers(to))}/file', 'ok 100')

    def test_https_nobody_should_trust(self):
        def newest_only(context):
            context.minimum_version = ssl.TLSVersion.TLSv1_3

        for name, says in (('later', 'ok 100'), ('expired', 'its certificate is over'), ('elsewhere', 'that site shows a certificate of another'),
                           ('unknown', 'nobody it knows'), ('liar', 'nobody it knows')):
            self.check(f'https://localhost:{self.site(name)}/file', says)
        self.check(f'https://localhost:{self.site("good", newest_only)}/file', 'no safe line')
        self.assertEqual(self.asked, ['/file'])


if __name__ == '__main__':
    unittest.main()
