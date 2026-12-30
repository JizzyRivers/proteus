# adding a recomp

one folder each, next to the launchers `default.xbe`:

```
recomps/tsfp/recomp.ini
recomps/tsfp/us.rcp
```

## recomp.ini

```
name = TimeSplitters Future Perfect
play = TimeSplitters DX
version = 10
file = online.xbe
patch = us.rcp
patch = eu.rcp
feature = online story co-op, 2 players
next = the pal version
```

| key | what |
|---|---|
| `name` | the game, 30 letters fit on the screen |
| `play` | what ur version is called, shows up as "play TimeSplitters DX". 22 letters fit |
| `version` | numbers n dots, like `10` or `0.5`. proteus tells people when the store knows a higher one for the same `play` |
| `file` | the xbe it makes next to `default.xbe`. letters, numbers, `. _ -`, ends in `.xbe`, 38 max. never `default.xbe` or `default-original.xbe`. **pick a name the game doesnt already use, it gets overwritten** |
| `patch` | one per retail version of the game, up to 8. a `.rcp`, somebodys `.jmp` with a version code in it, or an `.xdelta` |
| `instead` | words that are in the notes of a patch thats the same thing as this, like `Crystal Edition`. then that patch dont show up a second time in the patches |
| `feature` | one thing thats in it, up to 6 of these. X on the games page shows them. about 34 letters fit |
| `next` | one thing ur working on, up to 4. only put stuff here ur really gonna do |

| `repo` | `who/what` on github. proteus looks there for new versions, see below |
| `from` | `us.rcp some/folder/a long name.JMP`: that patch isnt in the release, its this file in the repo |
| `from` | `a.xdelta release:their-mod_v*.xdelta`: its in the release but called somethin else, `*` is anything. `a.xdelta release:their-mod-v*.zip\|*/usa/default.xbe.xdelta`: its inside a zip of the release. just one file can fit or it takes none |
| `early` | `yes`: pre-releases count too, for people who only make those. say in a `feature` that its an early one |

the whole file has to stay under 4 kb. proteus 0.4 n older skip `feature` n `next`

`;` or `#` starts a comment. if any patch in the folder is broken the whole recomp is left out

## updates

with `repo = JizzyRivers/timesplitters-dx` proteus looks at the **latest release** of that repo when it starts. to put out a new version:

1. make a release w the version in its tag: `build-12`, `v1.3`, `1.10`. higher than wats out
2. put the `.rcp` files in it, same names as in `recomp.ini`. n the `recomp.ini` too if somethin in it changed
3. done. every proteus w a cable gets it the next time it starts n builds it

`file` has to stay the same. is somethin missing or broken in there, everybody just keeps the one they have. pre-releases n drafts dont count, good for testin

a folder w only a `recomp.ini` works too (version `0`), then proteus gets the patches the first time its online. only for patches, not for a complete xbe

## ur game can say it too

people patch once n then only ever start the game. so the game can look for a new version itself n send them over to proteus for it:

- wats out: `http://api.xboxhomebrew.store/api/recomps/v1/latest`, plain text, a line each: `play`, a tab, the version. its plain http, so its only good for saying somethin is out. never load anythin cause of it
- where proteus is: `E:\XboxHomebrew\proteus.txt`, one line, his path like `\Device\Harddisk0\Partition1\Apps\Proteus\default.xbe`. he writes it when he starts from the hard drive (0.9 n up). older ones dont, so look in the usual folders as well
- start him with this in the launch data (type `LDT_TITLE`), n the rest zero:

```c
struct { char magic[8];     /* "PRUPDATE" */
         char path[256];    /* wat to start after: ur own path, XeImageFileName */
         char play[48]; };  /* play from the recomp.ini */
```

he gets wats new over https like always, builds it, patches on top n all, n starts ur game again. nothin new or no cable: same, just quicker or a bit later. B stops it n they stay in proteus. ones older than 0.9 dont know the note, they get the update but dont start the game after

## a complete xbe instead of a patch

for recomps that are their own xbe n only need the games files (maps, sounds). no `patch` lines, these instead:

```
xbe = myrecomp.xbe
title = 4D530004
sha256 = <sha-256 of myrecomp.xbe>
```

`title` is the title id of the retail game, any region or version of it counts. it gets copied into the game folder as `file`. only for xbes ur allowed to share, n put the licence n a link to the source in the folder too if it needs that

## a big `.jmp` as a version

some patches are more like a whole new version of the game. put the `.jmp` in the folder like it is n say `patch = that.jmp`, then its on the games list with a name n all that. it needs the crc of the retail xbe in it. ask whoever made it before u share it like that

## an `.xdelta` as a version

most mods come as one. it dont say what game its for so u gotta, n that line goes before its `patch`:

```
title = 54540082
patch = usa.xdelta
title = 54540086
patch = eur.xdelta
```

xdelta3 puts checksums in it, so on the wrong xbe it just doesnt fit. made without em (`-n`)? then put `original = <sha-256 of the xbe its for>` before the `patch` too. no second compression in it (`-S none`) n no lzma. it has to be ok w whoever made it: a open license on their repo or they said yes

## what ur xbe has to do

- find its files on `D:`. thats the game folder, same as retail
- run under any name. its `default.xbe` while its switched on (thats how the dashboard starts it) n `file` while its off. the retail one is `default-original.xbe` while urs is on, so dont open either of them by name
- saves: with the same title id as retail u share its saves, so dont change the save format. or use ur own title id n u get ur own saves

## the .rcp file

`tools/make_patch.py` writes it, this is for the curious. all numbers are 32 bit little endian

| at | what |
|---|---|
| 0 | `RCP1` |
| 4 | size of the retail xbe |
| 8 | sha-256 of it, with the masked bytes as zeros (32 bytes) |
| 40 | size of the custom xbe |
| 44 | sha-256 of it (32 bytes) |
| 76 | title id of the retail game |
| 80 | how many masks, 8 max |
| 84 | how many edits |
| 88 | the masks: offset, length |
| then | the edits: offset, length, the bytes |

- masks are the bits ripping tools change (signature, media flags, region). they dont count for "is this the right game", n the patch always brings its own bytes for them, so the result is the same for everybody
- to build: the retail file, cut or filled with zeros to the custom size, then the edits on top. edits are in order n never overlap
- the launcher checks the retail hash, the result hash, then reads the finished file back off the drive n checks it again. only then does it get its real name

a patch has whatever u changed or added in it, so if thats game code, its still game code. ur call where u put it, it doesnt go in this repo
