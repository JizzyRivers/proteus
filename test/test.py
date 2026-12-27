#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""python3 test/test.py    needs linux n gcc. The launcher's own code, on made-up xbes."""

import hashlib
import os
import random
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'tools'))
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
                        HERE / '../src/recomp.c', HERE / '../src/sha256.c'], check=True)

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
        for name in ('default.xbe', 'DEFAULT.XBE', '../online.xbe', '..\\online.xbe', 'online', 'a' * 40 + '.xbe', ''):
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


if __name__ == '__main__':
    unittest.main()
