#!/bin/sh
# Makes out/Proteus-<version>.zip (nomad) n out/Pharos-<its version>.zip: both with the recomps
# that are ok to share. Nothing gets published, that is up to u. Every proteus gets it by itself then:
# the release has to be v<version> with this zip in it, called like it is. The one of pharos goes in the same release.
#   ./release.sh [folder of another recomp, with its recomp.ini] ...
set -e
cd "$(dirname "$0")"
tsfp=https://github.com/JizzyRivers/timesplitters-dx
bfdx=https://github.com/JizzyRivers/brute-force-dx
gddx=https://github.com/JizzyRivers/gauntlet-dx
hldx=https://github.com/JizzyRivers/halo-dx
version=$(sed -n 's/^#define VERSION "\([0-9]*\..*\)"/\1/p' src/main.c)
pharos=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/dash.c)

./build.sh >/dev/null
./build.sh pharos >/dev/null
mkdir -p out/downloads/tsfp out/downloads/bfdx out/downloads/gddx out/downloads/hldx
get() {
  [ -f "out/downloads/$1" ] || curl -fsSL -o "out/downloads/$1" "$3"
  echo "$2  out/downloads/$1" | sha256sum -c --quiet
}
get tsfp/us.rcp 4fba5758f22fbd12badcf4c58deb1accdf6eff696c0b2cb808d1379744b8589b "$tsfp/releases/download/build-12/us.rcp"
get tsfp/recomp.ini 86da6af6bd8a8fddb86cb06bf2a5b7d10daea62248cfb62fac1a18610db39723 "$tsfp/releases/download/build-12/recomp.ini"
get tsfp/NOTICE.md 77e017935f164a6a784823e60647b3eebfc427d20a7fd672217ff9a96f7d859d "$tsfp/raw/build-12/NOTICE.md"
get bfdx/us.rcp b83c4840ec2a15d52a010930e8872871b5866f35f5bf8c8413a6163945e5d8d0 "$bfdx/releases/download/build-4/us.rcp"
get bfdx/recomp.ini ecb3e457a57dd203219b3fb080ae4f86389423c5e2883dafb6ef2db5ac210cbc "$bfdx/releases/download/build-4/recomp.ini"
get bfdx/NOTICE.md 2a111389264008f4bce10df50e6d3799367d9c51ea5939b310e23a6d383c85cc "$bfdx/raw/build-4/NOTICE.md"
get gddx/us.rcp 796994840030c48786bf02763f21bd31902a379be2f9b1108384aec73130f2f7 "$gddx/releases/download/build-5/us.rcp"
get gddx/recomp.ini e39fddef6dea0a86f8f2f1a2633bfc9223e17b32511618750be0b3b20d9b35a5 "$gddx/releases/download/build-5/recomp.ini"
get gddx/NOTICE.md 70d4d7fe81566f53988c20d99f6b939387ddcc656c5344b796d649f73f390a54 "$gddx/raw/build-5/NOTICE.md"
get hldx/us.rcp 8d6e13551b26a375eae66c1d5ca0d4c5923137f92c780334d79b562cc069b3a9 "$hldx/releases/download/build-1/us.rcp"
get hldx/recomp.ini c2076c6fb864247c5b9ad18e1493dbd4512a9ac2b44dd44f54cf71dca8d45492 "$hldx/releases/download/build-1/recomp.ini"
get hldx/NOTICE.md ffb77183c12dd41bd52bb46bacea2bbcb977145359a08181f48788e407ff5e59 "$hldx/raw/build-1/NOTICE.md"
python3 - "$version" "$pharos" "$@" <<'PY'
import hashlib
import sys
import zipfile
from pathlib import Path

version, pharos, *others = sys.argv[1:]
files = {'default.xbe': Path('out/launcher/default.xbe').read_bytes(),
         'default.tbn': Path('default.tbn').read_bytes(),       # (the picture that dashboards show)
         'LICENSE.txt': b'\n\n'.join(Path(one).read_bytes() for one in
                                  ('LICENSE', 'fonts/Archivo-OFL.txt', 'fonts/Rakkas-OFL.txt',
                                               'src/bearssl/LICENSE.txt')),
         'patches/README.md': Path('docs/PATCHES.md').read_bytes()}
for folder in map(Path, ['out/downloads/tsfp', 'out/downloads/bfdx', 'out/downloads/gddx', 'out/downloads/hldx', 'recomps/vccrystal', 'recomps/swrotscoop', 'recomps/sa-ps2', 'recomps/petitcopter', *others]):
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
# (no folder around it: the store's xbox app puts it in one, by hand u make "Proteus" or "Pharos")
def pack(name, files):
    with zipfile.ZipFile(name, 'w', zipfile.ZIP_DEFLATED) as out:
        folders = {'/'.join(path.split('/')[:i]) + '/' for path in files for i in range(1, path.count('/') + 1)}
        for folder in sorted(folders):
            out.writestr(folder, b'')
        for path, data in sorted(files.items()):
            out.writestr(path, data)
            print(f'{len(data):>9,}  {path}')
    print(name)

pack(f'out/Proteus-{version}.zip', files)
skins = Path('out/pharos/skins')
pack(f'out/Pharos-{pharos}.zip', {**files,
    'default.xbe': Path('out/pharos/default.xbe').read_bytes(),
    'default.tbn': Path('out/pharos/default.tbn').read_bytes(),
    **{f'skins/{one.relative_to(skins).as_posix()}': one.read_bytes() for one in skins.rglob('*') if one.is_file()}})
PY
