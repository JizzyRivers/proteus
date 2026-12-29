#!/bin/sh
# Makes out/Proteus-<version>.zip: the launcher with the recomps that are ok to
# share. Nothing gets published, that is up to u. Every proteus gets it by itself then:
# the release has to be v<version> with this zip in it, called like it is.
#   ./release.sh [folder of another recomp, with its recomp.ini] ...
set -e
cd "$(dirname "$0")"
tsfp=https://github.com/JizzyRivers/timesplitters-dx
bfdx=https://github.com/JizzyRivers/brute-force-dx
gddx=https://github.com/JizzyRivers/gauntlet-dx
version=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/main.c)

./build.sh >/dev/null
mkdir -p out/downloads/tsfp out/downloads/bfdx out/downloads/gddx
get() {
  [ -f "out/downloads/$1" ] || curl -fsSL -o "out/downloads/$1" "$3"
  echo "$2  out/downloads/$1" | sha256sum -c --quiet
}
get tsfp/us.rcp 4fba5758f22fbd12badcf4c58deb1accdf6eff696c0b2cb808d1379744b8589b "$tsfp/releases/download/build-12/us.rcp"
get tsfp/recomp.ini 86da6af6bd8a8fddb86cb06bf2a5b7d10daea62248cfb62fac1a18610db39723 "$tsfp/releases/download/build-12/recomp.ini"
get tsfp/NOTICE.md 77e017935f164a6a784823e60647b3eebfc427d20a7fd672217ff9a96f7d859d "$tsfp/raw/build-12/NOTICE.md"
get bfdx/us.rcp 47a438f4a61d57662ec5f503854a21fa19cf03e88da44f0d0441addfdae71659 "$bfdx/releases/download/build-3/us.rcp"
get bfdx/recomp.ini 2a08a1b5303d1412c96ea76a707daa8406d5ae73b4d7eb07f131b0b666fe15ab "$bfdx/releases/download/build-3/recomp.ini"
get bfdx/NOTICE.md 2a111389264008f4bce10df50e6d3799367d9c51ea5939b310e23a6d383c85cc "$bfdx/raw/build-3/NOTICE.md"
get gddx/us.rcp 2fd0990bc54cb58ca2c13ecc3ee28f52567644e7b1366df10c7c5b432e6914be "$gddx/releases/download/build-2/us.rcp"
get gddx/recomp.ini f18f69b15349b19d5d12ab43f3136862d1e260534e77f43a91feedd03000d84f "$gddx/releases/download/build-2/recomp.ini"
get gddx/NOTICE.md 70d4d7fe81566f53988c20d99f6b939387ddcc656c5344b796d649f73f390a54 "$gddx/raw/build-2/NOTICE.md"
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
for folder in map(Path, ['out/downloads/tsfp', 'out/downloads/bfdx', 'out/downloads/gddx', 'recomps/vccrystal', *others]):
    for one in folder.iterdir():
        files[f'recomps/{folder.name}/{one.name}'] = one.read_bytes()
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
