# proteus pharos

proteus as a whole dash. the lighthouse, it shows u everything thats on the island. the normal proteus (nomad, for people who like the dash they got) is one folder up

**super early.** its the `Pharos` zip in the [releases](https://github.com/JizzyRivers/proteus/releases), everything in it goes in a folder like `E:\Apps\Pharos`. it starts like any other app, keep ur own dash as the one the xbox boots into. from 0.4.1 on it updates itself

**known problem:** a few times, after a restart on a real xbox, it came back w no network or didnt come back at all. found one reason: when the network card said no at the start, the error message about it froze the whole xbox, n nothing tried again. both r fixed (only tested in xemu, so idk yet if that was all of it). if u see it turn the xbox off n on n tell me. the error 21 when u restarted right after it looked for new things should be fixed: 14 restarts in a row at the worst moment n all of em came back

## wat works

- looks thru E: F: G: n up for games, homebrew, emulators n apps by itself, no shortcuts to make. it remembers the list after that
- the `_resources` art packs, the ones [XBMC4Gamers](https://github.com/Rocky5/XBMC4Gamers) uses: poster, the games own fan art (blurry n dark) behind everything, year n rating in the list. **Y** is the info page: synopsis, stars, esrb, then genre, makers, players n online, then every picture there is. left n right go thru em. dont like it behind the list? settings, the games' own art, off
- **videos**: stay on a game for a sec n its video plays, w sound. **Y** has it big. it takes the ones of the dragon dashboard (`Apps\Dragon\- Dragon Media`, on any drive) or a `FolderArt.xmv` / `_resources\media\preview.xmv` in the games own folder. START, settings, videos: on, no sound, off
- **missing art**: settings, get missing art. it looks up games that have no `_resources` on [rocky5's](https://github.com/Rocky5/XBMC4Gamers) artwork server n puts their pack next to em, the one ur on first. off till u turn it on, n it never touches art thats there already (rocky5 said linkin to it is cool)
- **the store**: START, store. everything on [xboxhomebrew.store](https://xboxhomebrew.store), by kind or search, A puts it on a drive n its on ur shelf right away. same one as in nomad, [more here](../README.md#the-store)
- **updates itself**: cable in, it looks for a newer pharos some seconds after the start, gets it on the side n then asks. A puts it in n it starts again, B is later (it asks again at the next start). the one u had is `default.old` next to it. ur skins n settings stay. dont want it? settings, new versions, off. newer dx builds r still BACK, mods
- opens an emulator n shows whats in it, w every kind of art thats in there: box, 3d box, cart, titles, screens n so on
- starts the game straight in the emulator, for the ones that take that (it checks). quit n ur back in pharos on that game
- favourites, recents, search
- its own ftp server, user n password `xbox`. every drive is a folder in there, C: is locked till u open it
- **mods**: BACK on a game (its in the line at the bottom), then mods. dx versions, crystal edition, jays patches n trainers, all switches in one list, only what fits ur version. put it in n the game starts like that, all off n its ur own again. works in a folder n in a `.cci` / `.iso`. jays whole collection n newer dx builds come in over the cable. got nomad on there w patches already? it uses those. [docs/PATCHES.md](../docs/PATCHES.md)
- **skins**: one text file n whatever pngs u want, it changes while u save it over ftp. [docs/SKINS.md](../docs/SKINS.md)
- a file manager: copy, move, rename, delete, new folders, across drives. it never writes over something thats there
- START is the back room: look for new things, files, u pick one, the disc, restart, turn off, n the settings: skin, screen saver, ftp, clock from the net, fan, front light, eeprom backup, clear the caches. harbor links this xbox n ur discord, n shows which friends r on. drives, temps n the address r in there too

out of the box it looks like greek pots: dark clay, light clay, a pot for every kind of thing n an eye that lets a vine grow around the box art. all of it is drawn by code (`src/pottery.c`), keep it like that n keep it calm

## the ftp

on a real xbox w a 100 mbit cable: 9 MB a second up, 10 down. 10 connections at once. it goes on where it stopped (REST, APPE), keeps the dates, takes files up to 4 gb, n says it when a name is too long for the xbox instead of cuttin it. `SITE RunXBE(E:\Apps\Thing\default.xbe)`, `SITE REBOOT` n `SITE SHUTDOWN` work too. somebody presses A on a game while a file still comes in? it asks first

dont open it to the internet, ftp has no secrets

on a real xbox (64 mb, cerbios): 1532 things found, the list is there in 0.2 seconds n it checks em behind that (20 seconds, u can go on). 2 tb partitions take the xbox 5 to 10 seconds each to wake up, u can look thru the list while it does. an emulator w 584 games opens in 0.15. startin a game works on the real one too, comin back into the emulator list only ran in xemu so far

## wat it needs, grab one

- **mp4 previews.** some packs have a `preview.mp4`, thats h264 n there is no player for that in here
- music, n names for the saves (the game menu opens the folder)
- friends n whos playin wat, from [harbor](https://harbor.xboxhomebrew.store). START, harbor has the ones that r on. msgs u still read on the website
- emulators that want somethin else than a file name (mame n friends)

## build it

[nxdk](https://github.com/XboxDev/nxdk) set up, then one folder up

```
NXDK_DIR=/path/to/nxdk ./build.sh pharos
```

wats in `out/pharos` goes in a folder like `E:\Apps\Pharos`. the dx games go in its `recomps` folder, same as nomad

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
| `src/shop.c`, `src/shopping.c` | the store: the list n the unpacking (runs on a pc too, `test/shop.c`), n the thread that gets it |
| `src/xmv`, `src/movie.c` | the video player, n the threads that keep it n the sound going (`test/xmv.c`). **`src/xmv` is LGPL, it comes from ffmpeg** |
| `src/films.c` | which video is for which game (`test/films.c`) |
| `src/artwork.c`, `src/artist.c` | which art pack is for which game (`test/artwork.c`), n the thread that gets em |
| `src/mods.c` | the mods menu gets its own thread here, `src/patches.c` n `src/recomp.c` do the work (same ones as nomad) |
| `src/trainer.c`, `tools/trainer.s` | puts a trainer in an xbe, n the bit of code that runs it (`test/trainer.py` runs it on a made-up cpu, n one ran on a real xbox) |
| `src/skin.c`, `pharos/skins` | skins |
| `src/manager.c` | the file manager (`test/manager.c`) |
| `src/console.c`, `src/settings.c` | fan, light, temps, clock, n what u set |
| `src/renewal.c` | gets a newer pharos, `src/update.c` puts it in (same one as nomad) |
| `src/pads.c` | the controllers come up on the side |
| `src/remote.c` | the DEV thing |

no game files, roms or art in here n dont send any
