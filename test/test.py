#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""python3 test/test.py    needs linux n gcc. The launcher's own code, on made-up xbes."""

import hashlib
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / 'tools'), str(HERE)]
import images  # noqa: E402
import make_patch  # noqa: E402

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


class Launcher(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.cli = Path(cls.built.name) / 'cli'
        subprocess.run(['gcc', '-std=c99', '-D_DEFAULT_SOURCE', '-g', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-Wno-format-truncation', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-o', cls.cli, HERE / 'cli.c', HERE / 'files_posix.c',
                        HERE / '../src/recomp.c', HERE / '../src/image.c', HERE / '../src/patches.c', HERE / '../src/unzip.c', HERE / '../src/newest.c',
                        HERE / '../src/sha256.c'], check=True)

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
        for broken in (b'', b'RCF2', b'x' * 20000, (self.root / 'found.txt').read_bytes() + b'no bar\n'):
            (self.root / 'found.txt').write_bytes(broken)
            self.assertNotIn('recalled', self.run_cli(**where))


if __name__ == '__main__':
    unittest.main()
