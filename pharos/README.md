# proteus pharos

proteus as a whole dash. the lighthouse, it shows u everything thats on the island. the normal proteus (nomad, for people who like the dash they got) is one folder up

**super early.** it aint in any release. it starts like any other app, keep ur own dash as the one the xbox boots into

## wat works

- looks thru E: F: G: n up for games, homebrew, emulators n apps by itself, no shortcuts to make. it remembers the list after that
- box art n the words from the `_resources` art packs
- opens an emulator n shows whats in it, w every kind of art thats in there: box, 3d box, cart, titles, screens n so on
- starts the game straight in the emulator, for the ones that take that (it checks). quit n ur back in pharos on that game
- favourites, recents, search
- its own ftp server, user n password `xbox`. every drive is a folder in there, C: is locked till u open it
- START is the back room: look for new things, ftp on/off, lock C:, restart, turn off. drives, temps n the address r in there too

it looks like greek pots: black glaze, clay, a pot for every kind of thing n an eye that lets a vine grow around the box art. all of it is drawn by code (`src/pottery.c`), keep it like that n keep it calm

## the ftp

on a real xbox w a 100 mbit cable: 9 MB a second up, 10 down. 10 connections at once. it goes on where it stopped (REST, APPE), keeps the dates, takes files up to 4 gb, n says it when a name is too long for the xbox instead of cuttin it. `SITE RunXBE(E:\Apps\Thing\default.xbe)`, `SITE REBOOT` n `SITE SHUTDOWN` work too. somebody presses A on a game while a file still comes in? it asks first

dont open it to the internet, ftp has no secrets

on a real xbox (64 mb, cerbios): 1532 things found, the list is there in 0.2 seconds n it checks em behind that (20 seconds, u can go on). 2 tb partitions take the xbox 5 to 10 seconds each to wake up, u can look thru the list while it does. an emulator w 584 games opens in 0.15. startin a game n comin back only ran in xemu so far

## wat it needs, grab one

- **preview videos.** theyre xmv n nxdk has no player for that. this is the big one
- a file manager on the xbox itself
- settings (ftp name n password r fixed for now), skins
- friends n whos playin wat, from [xboxhomebrew.store](https://xboxhomebrew.store)
- emulators that want somethin else than a file name (mame n friends)

## build it

[nxdk](https://github.com/XboxDev/nxdk) set up, then one folder up

```
NXDK_DIR=/path/to/nxdk ./build.sh pharos
```

wats in `out/pharos` goes in a folder like `E:\Apps\Pharos`

## work on it w a real xbox

```
make NXDK_DIR=/path/to/nxdk DEV=192.168.x.y
```

w the address of ur pc in there. then that pc, n no other, can take pictures, press buttons n swap builds over the network. works for the normal proteus too. **never put a build like that in a release**

```
python tools/remote.py XBOX-IP shot now.png
python tools/remote.py XBOX-IP press down*3,a wait 1 shot next.png
python tools/remote.py XBOX-IP put bin/default.xbe "E:\Apps\Pharos\default.xbe" run "E:\Apps\Pharos\default.xbe"
```

on a devkit or in cerbios debug mode the monitor has the network, so there its `tools/monitor.py`, same idea. buttons, pictures n files go thru the monitor

## the files

| file | wat |
|---|---|
| `src/dash.c` | buttons, threads, startin stuff |
| `src/pharos.c` | everything u see, runs on a pc too (`test/preview_pharos.c`) |
| `src/pottery.c` | the pots, the borders, the vine |
| `src/ftp.c` | the ftp server, runs on a pc too (`test/ftp_pc.c`, n `test/ftp.py` goes at it) |
| `src/fast.c`, `pharos/checksum.c`, `sockets.c`, `buffers.c` | why its fast: nxdk copies a byte at a time n has room for 4 sockets |
| `src/library.c` | the list n the lookin around (`test/library.c`) |
| `src/emulator.c` | whats in an emulator n how to start a game in it |
| `src/about.c` | the words about a game |
| `pharos/family.c`, `src/proteus.c` | the lighthouse, the eye, the letters n the colors |
| `src/pads.c` | the controllers come up on the side |
| `src/remote.c` | the DEV thing |

no game files, roms or art in here n dont send any
