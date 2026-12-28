#!/bin/sh
# Makes out/Proteus-<version>.zip: the launcher with the recomps that are ok to
# share. Nothing gets published, that is up to u.
#   ./release.sh [folder of another recomp, with its recomp.ini] ...
set -e
cd "$(dirname "$0")"
warthog=https://github.com/ChupathingyCE/warthog-xbox/releases/download/test-20261226/chupathingy-xbox-test-20261226.zip
warthog_sha=373e3020334d08e95d5258e99c00ff2a30f4699ce7802288f17a19ae6c3e78f6
tsfp=https://github.com/JizzyRivers/TSFP-Online
version=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/main.c)

./build.sh >/dev/null
mkdir -p out/downloads/tsfp
get() {
  [ -f "out/downloads/$1" ] || curl -fsSL -o "out/downloads/$1" "$3"
  echo "$2  out/downloads/$1" | sha256sum -c --quiet
}
get warthog.zip "$warthog_sha" "$warthog"
get tsfp/us.rcp f8842b128ac9f6d95efc5aa9d473a08bfe6420fe5414ce6874e0eb6dce45d450 "$tsfp/releases/download/build-9/us.rcp"
get tsfp/recomp.ini 950f107b91b8017d8ad08a20da1e60b5c95b507981396c72a30fea7d483c09cb "$tsfp/releases/download/build-9/recomp.ini"
get tsfp/NOTICE.md 77e017935f164a6a784823e60647b3eebfc427d20a7fd672217ff9a96f7d859d "$tsfp/raw/build-9/NOTICE.md"
python3 - "$version" "$@" <<'PY'
import hashlib
import sys
import zipfile
from pathlib import Path

version, *others = sys.argv[1:]
files = {'default.xbe': Path('out/launcher/default.xbe').read_bytes(), 'LICENSE.txt': Path('LICENSE').read_bytes()}
for one in Path('release/warthog').iterdir():
    files[f'recomps/warthog/{one.name}'] = one.read_bytes()
with zipfile.ZipFile('out/downloads/warthog.zip') as build:
    files['recomps/warthog/warthog-build.xbe'] = build.read('Warthog/default.xbe')
    files['recomps/warthog/LICENSE'] = build.read('Warthog/LICENSE')
for folder in map(Path, ['out/downloads/tsfp', *others]):
    for one in folder.iterdir():
        files[f'recomps/{folder.name}/{one.name}'] = one.read_bytes()
for path, data in files.items():        # what the launcher would refuse
    if path.endswith('recomp.ini'):
        for line in data.decode().splitlines():
            key, _, value = (part.strip() for part in line.partition('='))
            if key == 'xbe':
                xbe = files[f'{path[:-10]}{value}']
            if key == 'patch':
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
