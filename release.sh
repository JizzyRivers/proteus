#!/bin/sh
# Makes out/Proteus-<version>.zip (nomad) n out/Pharos-<its version>.zip: both with the recomps
# that are ok to share. Nothing gets published, that is up to u. Every proteus gets it by itself then:
# the release has to be v<version> with this zip in it, called like it is. The one of pharos goes in the same release,
# every pharos from 0.4.1 on gets it by the version in its name. (a tag without the v: the store says nothin on discord)
#   ./release.sh [folder of another recomp, with its recomp.ini] ...
set -e
cd "$(dirname "$0")"
tsfp=https://github.com/JizzyRivers/timesplitters-dx
bfdx=https://github.com/JizzyRivers/brute-force-dx
gddx=https://github.com/JizzyRivers/gauntlet-dx
hldx=https://github.com/JizzyRivers/halo-dx
nfdx=https://github.com/JizzyRivers/nightfire-dx
version=$(sed -n 's/^#define VERSION "\([0-9]*\..*\)"/\1/p' src/main.c)
pharos=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/dash.c)

./build.sh >/dev/null
./build.sh pharos >/dev/null
mkdir -p out/downloads/tsfp out/downloads/bfdx out/downloads/gddx out/downloads/hldx out/downloads/nfdx
get() {
  [ -f "out/downloads/$1" ] || curl -fsSL -o "out/downloads/$1" "$3"
  echo "$2  out/downloads/$1" | sha256sum -c --quiet
}
get tsfp/us.rcp c09dff29dda87b3c5e85dbb4af52b76e59e1339b6d920a948408002ffbef8923 "$tsfp/releases/download/build-14/us.rcp"
get tsfp/recomp.ini 316da3877b208ce76a1295cbeb7cc4c745b80a7cd1556ae90c2a3dba2b1bc4cd "$tsfp/releases/download/build-14/recomp.ini"
get tsfp/NOTICE.md 77e017935f164a6a784823e60647b3eebfc427d20a7fd672217ff9a96f7d859d "$tsfp/raw/build-14/NOTICE.md"
get bfdx/us.rcp 00b32a2cc131f7c614f165eb4b2a209faee0d2cd81798078cf03e3fb5b24e9eb "$bfdx/releases/download/build-5/us.rcp"
get bfdx/recomp.ini 3996e327037ca1f9e56f2a54c92c66b38300e376e4da10a7836f142bd7ebc0fe "$bfdx/releases/download/build-5/recomp.ini"
get bfdx/NOTICE.md 2a111389264008f4bce10df50e6d3799367d9c51ea5939b310e23a6d383c85cc "$bfdx/raw/build-5/NOTICE.md"
get gddx/us.rcp 87af1b840b25cb2d842b464a3a6e91406aa09b9060ee63bee7b601b169c997ef "$gddx/releases/download/build-6/us.rcp"
get gddx/recomp.ini e3d3e1d1d5b641ccb3787ba202f973178df91e56782bc820ae5ebb5246066258 "$gddx/releases/download/build-6/recomp.ini"
get gddx/NOTICE.md 70d4d7fe81566f53988c20d99f6b939387ddcc656c5344b796d649f73f390a54 "$gddx/raw/build-6/NOTICE.md"
get hldx/us.rcp 3576f344432eb4ab765f36d8e24d0d4b63089ac9517607831539dfb7f2c0b89b "$hldx/releases/download/build-3/us.rcp"
get hldx/recomp.ini b75f2bbe8f95d46ade7fe010b4b5f67ea728b7ca6699bbbec6d659264b10bddb "$hldx/releases/download/build-3/recomp.ini"
get hldx/NOTICE.md ffb77183c12dd41bd52bb46bacea2bbcb977145359a08181f48788e407ff5e59 "$hldx/raw/build-3/NOTICE.md"
get nfdx/us.rcp 3b8b529996cf00da5a0b06c86c9de7d949047c86c7e4cb41632d2e5cb76ca293 "$nfdx/releases/download/build-1/us.rcp"
get nfdx/recomp.ini bf3f49ce118be46c081f960aba3446e0a8e562a1f153d0334dcd3610eb6244de "$nfdx/releases/download/build-1/recomp.ini"
get nfdx/NOTICE.md 1f74d4fa7fff69f5f98516ec384a4a33751c64c6a9d0a8bc344c85ebbeaeaccf "$nfdx/raw/build-1/NOTICE.md"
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
for folder in map(Path, ['out/downloads/tsfp', 'out/downloads/bfdx', 'out/downloads/gddx', 'out/downloads/hldx', 'out/downloads/nfdx', 'recomps/vccrystal', 'recomps/swrotscoop', 'recomps/sa-ps2', 'recomps/petitcopter', *others]):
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
    'LICENSE-xmv.txt': Path('src/xmv/LICENSE').read_bytes(),       # (the videos: lgpl, it has to come along)
    **{f'skins/{one.relative_to(skins).as_posix()}': one.read_bytes() for one in skins.rglob('*') if one.is_file()}})
PY
