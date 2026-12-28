#!/bin/sh
# Builds in nxdk's docker image, on a copy.
#   ./build.sh        out/launcher/: goes in a folder on the console's hard
# drive, with whatever is in recomps/
#   ./build.sh test   out/RecompLauncherTest.iso: the launcher with two
# made-up games that it puts on E: itself. For xemu, or a console, with no real game
set -e
cd "$(dirname "$0")"
mkdir -p out

nxdk() {
  docker run --rm --network none -v "$PWD":/launcher:ro -v "$PWD/out":/out xboxdev/nxdk:latest sh -ec '
    mkdir /work && cd /launcher && cp -r Makefile src test recomps /work && cd /work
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
      cp "$which/bin/default.xbe" "/out/test/$which.xbe"
    done'
  python3 test/testgame/make.py out/test
  nxdk '
    mkdir -p bin && cp -r /out/test/games /out/test/recomps bin
    make -j4 CFLAGS="-O2 -Wall -DTEST_GAME"
    cp RecompLauncher.iso /out/RecompLauncherTest.iso'
  ls -l out/RecompLauncherTest.iso
else
  nxdk '
    make -j4
    mkdir -p /out/launcher && rm -rf /out/launcher/recomps
    cp -r bin/default.xbe recomps /out/launcher
    rm -f /out/launcher/recomps/README.md'
  find out/launcher -type f
fi
