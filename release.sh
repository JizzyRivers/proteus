#!/bin/sh
# Makes out/Proteus-<version>.zip: the launcher with the recomps that are ok to
# share. Nothing gets published, that is up to u. Every proteus gets it by itself then:
# the release has to be v<version> with this zip in it, called like it is.
#   ./release.sh [folder of another recomp, with its recomp.ini] ...
set -e
cd "$(dirname "$0")"
tsfp=https://github.com/JizzyRivers/timesplitters-dx
version=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/main.c)

./build.sh >/dev/null
mkdir -p out/downloads/tsfp
get() {
  [ -f "out/downloads/$1" ] || curl -fsSL -o "out/downloads/$1" "$3"
  echo "$2  out/downloads/$1" | sha256sum -c --quiet
}
get tsfp/us.rcp f317b43d0ea2a39280d54ce7c2f4664e2782cb5bbeaca0d6f5af59c37fcd200f "$tsfp/releases/download/build-11/us.rcp"
get tsfp/recomp.ini 8a73d26ed5fa3b377722684e88560c058ba31b2dc6d19502cb741bd491f4c341 "$tsfp/releases/download/build-11/recomp.ini"
get tsfp/NOTICE.md 77e017935f164a6a784823e60647b3eebfc427d20a7fd672217ff9a96f7d859d "$tsfp/raw/build-11/NOTICE.md"
python3 - "$version" "$@" <<'PY'
import hashlib
import sys
import zipfile
from pathlib import Path

version, *others = sys.argv[1:]
files = {'default.xbe': Path('out/launcher/default.xbe').read_bytes(),
         'default.tbn': Path('default.tbn').read_bytes(),       # (the picture that dashboards show)
         'LICENSE.txt': b'\n\n'.join(Path(one).read_bytes() for one in
                                  ('LICENSE', 'fonts/Archivo-OFL.txt', 'fonts/Rakkas-OFL.txt',
                                               'src/bearssl/LICENSE.txt')),
         'patches/README.md': Path('docs/PATCHES.md').read_bytes()}
for folder in map(Path, ['out/downloads/tsfp', 'recomps/vccrystal', *others]):
    for one in folder.iterdir():
        files[f'recomps/{folder.name}/{one.name}'] = one.read_bytes()
ini = files['recomps/tsfp/recomp.ini']      # (build 11 came out before there was a repo line)
if b'\nrepo' not in ini:
    files['recomps/tsfp/recomp.ini'] = ini.rstrip() + b'\nrepo = JizzyRivers/timesplitters-dx\n'
for path, data in files.items():        # what the launcher would refuse
    if path.endswith('recomp.ini'):
        for line in data.decode().splitlines():
            key, _, value = (part.strip() for part in line.partition('='))
            if key == 'xbe':
                xbe = files[f'{path[:-10]}{value}']
            if key == 'patch' and '\nversion = 0' not in data.decode():     # (0: it gets them itself)
                files[f'{path[:-10]}{value}']
            if key == 'sha256' and hashlib.sha256(xbe).hexdigest() != value:
                sys.exit(f'{path}: that is not the xbe it says')
    if any(len(name) > 42 for name in path.split('/')):
        sys.exit(f'{path}: too long a name for the console')
name = f'out/Proteus-{version}.zip'
# (no folder around it: the store's xbox app puts it in one, by hand u make "Proteus")
with zipfile.ZipFile(name, 'w', zipfile.ZIP_DEFLATED) as out:
    folders = {'/'.join(path.split('/')[:i]) + '/' for path in files for i in range(1, path.count('/') + 1)}
    for folder in sorted(folders):
        out.writestr(folder, b'')
    for path, data in sorted(files.items()):
        out.writestr(path, data)
        print(f'{len(data):>9,}  {path}')
print(name)
PY
