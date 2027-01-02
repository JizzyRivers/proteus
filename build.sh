#!/bin/sh
# Builds on ur own pc, always on a copy. With NXDK_DIR set it uses that nxdk (on
# windows: from msys2), without it nxdk's docker image.
#   ./build.sh        out/launcher/: nomad. goes in a folder on the console's hard
# drive, with whatever is in recomps/
#   ./build.sh pharos out/pharos/: pharos, the dash
#   ./build.sh test   out/ProteusTest.iso: the launcher with two
# made-up games that it puts on E: itself. For xemu, or a console, with no real game
set -e
cd "$(dirname "$0")"
mkdir -p out

# what to do is in $1, $OUT is out/
nxdk() {
  if [ -n "$NXDK_DIR" ]; then
    work=$(mktemp -d)
    git ls-files Makefile src pharos test recomps | tar -cf - -T - | tar -xf - -C "$work"
    code=0
    (export OUT="$PWD/out" NXDK_DIR PATH="$NXDK_DIR/bin:$PATH"; cd "$work" && sh -ec "$1") || code=$?
    rm -rf "$work"
    return $code
  fi
  docker run --rm --network none -e OUT=/out -v "$PWD":/launcher:ro -v "$PWD/out":/out xboxdev/nxdk:latest sh -ec '
    mkdir /work && cd /launcher && cp -r Makefile src pharos test recomps /work && cd /work
    eval "$("$NXDK_DIR/bin/activate" -s)"
    '"$1"'
    chown -R '"$(id -u):$(id -g)"' /out'
}

if [ "$1" = test ]; then
  mkdir -p out/test
  nxdk '
    for which in ORIGINAL CUSTOM; do
      cp -r test/testgame "$which"
      sed -i "1i #define WHICH \"$which\"" "$which/main.c"
      make -C "$which" -j4
      cp "$which/bin/default.xbe" "$OUT/test/$which.xbe"
    done'
  python3 test/testgame/make.py out/test
  nxdk '
    mkdir -p bin && cp -r "$OUT/test/games" "$OUT/test/recomps" bin
    make -j4 CFLAGS="-O2 -Wall -DTEST_GAME"
    cp Nomad.iso "$OUT/ProteusTest.iso"'
  ls -l out/ProteusTest.iso
elif [ "$1" = pharos ]; then
  nxdk '
    make -C pharos -j4
    mkdir -p "$OUT/pharos" && rm -rf "$OUT/pharos/skins" "$OUT/pharos/recomps"
    cp -r pharos/bin/default.xbe pharos/skins recomps "$OUT/pharos"
    rm -f "$OUT/pharos/recomps/README.md"'
  cp pharos/default.tbn LICENSE out/pharos
  cp src/xmv/LICENSE out/pharos/LICENSE-xmv
  ls -l out/pharos
else
  nxdk '
    make -j4
    mkdir -p "$OUT/launcher" && rm -rf "$OUT/launcher/recomps"
    cp -r bin/default.xbe recomps "$OUT/launcher"
    rm -f "$OUT/launcher/recomps/README.md"'
  find out/launcher -type f
fi
