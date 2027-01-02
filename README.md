# proteus
<a href="https://xboxhomebrew.store/browse/?app=proteus"><img src="https://xboxhomebrew.store/badge/available-dark.svg" height="48" alt="Available on the Xbox Homebrew Store"></a>

same game, different shape. one app for ur og xbox that plays recomps n custom versions of games u already own. it finds ur own copy on the hard drive, builds the custom version right next to it, n from then on ur dashboard starts that one. switch back to the original whenever u want

no game files in here n none get downloaded. u need ur own copy of the game, ripped to the hard drive

**heads up: brand new.** timesplitters co-op set up n played from it on a real xbox, from a folder n from inside a `.cci`. split images n `.iso` only ran in xemu (w cerbios) so far

press **X** on a game to see whats in it n whats comin up

when it starts w the cable in it looks at every games own repo on github for a newer release. is there one it gets it (the line at the bottom says so), then it asks. **A** puts it in n builds it, ur patches n on/off stay like u had em. **B** is later: nothin changes, it keeps wat it got n asks again the next time. a newer proteus goes the same way, from the releases in here: say yes n it swaps itself n starts again, the one u had is `default.old` next to it if u want it back. no cable? then u just play wat u got. dont want that for a game, take the `repo` line out of its `recomp.ini`

a game can ask him too: timesplitters dx says when theres a new build, u hit update in there, proteus gets it n starts the game again. hows that work: [docs/FORMAT.md](docs/FORMAT.md)

## the two of em

| | who its for |
|---|---|
| **nomad** | u like the dash u got. he pitches his tent next to it n takes care of ur games. its zip n the update are still called `Proteus` |
| **pharos** | u want a whole dash. the lighthouse, it shows u everything on the drives w the art. early, `Pharos` zip in the releases: [pharos/](pharos/README.md) |

same eye, same family

want friends, points or the store in ur own game or ur own dash? theres templates for both: [xboxhomebrew.store/developers](https://xboxhomebrew.store/developers/)

## games in it

| game | what u get | ur copy |
|---|---|---|
| timesplitters future perfect | [timesplitters dx](https://github.com/JizzyRivers/timesplitters-dx): online story co-op, friends n invites, shared mapmaker maps | US |
| brute force | [brute force dx](https://github.com/JizzyRivers/brute-force-dx): online campaign co-op, deathmatch, friends | US |
| gauntlet dark legacy | [gauntlet dx](https://github.com/JizzyRivers/gauntlet-dx): the whole game online for up to 4, ur own heroes, friends n invites | US |
| halo combat evolved | [halo dx](https://github.com/JizzyRivers/halo-dx): the whole campaign online for 2, friends n invites | US |
| 007 nightfire | [nightfire dx](https://github.com/JizzyRivers/nightfire-dx): matches online for 2, n co-op online in the exchange. **alpha**, no real xbox ran it yet | US |
| gta vice city | [crystal edition](https://github.com/JayYardley/GTA-Vice-City-Crystal-Edition) by jay: 720p, 60 fps, new camera n hud. proteus gets it straight from his repo, so cable in the first time | 5454000F n 54540073 |
| star wars episode III | [couch co-op](https://github.com/CouchCoOpRedux/swrots-coop-mod) by CouchCoOpRedux: the story for 2 on one xbox, hold back on pad 2 to join. early version, still in the works. comes from their repo too | US, 4C410017 |
| gta san andreas | [ps2 atmosphere](https://github.com/SalustLab/GTA_SA_XboxPS2Atmosphere) by SalustLab: the colors n haze of the ps2 one. comes from their repo too | 54540082, 545400A3, 54540086, 545400A4 |
| petit copter | [in english](https://github.com/XadPT/Petit-Copter_XBox-EN-Patch) by XadPT, the game only came out in japan. comes from their repo too | 41510001 |

somethin wrong in one of em, or u made it better? go to its repo n send a pull request. next release everybody has it

## how it works

1. looks thru E: F: G: (n up to N: on big drives) for games it knows, up to 3 folders deep, so `E:\Games\Whatever\default.xbe` is fine
   - `.cci` n `.iso` images work too, whole or split (`.1.cci`, `.2.cci`). no unpackin: the custom version goes in at the end of the image, so all it needs is a few MB. only if the image would get bigger than 4 GB it unpacks it to a normal folder first
   - it remembers what it found, press X to look again. if ur game isnt showing up it can look inside every single image, that takes a while
2. checks ur `default.xbe` is a version the recomp supports
3. **set up** makes the custom one from ur own xbe + a patch, in the same folder. it becomes the `default.xbe`, ur own one gets renamed to `default-original.xbe`
4. now just start the game from ur dashboard like always n its the custom version
   - in an image theres two xbes then n a few bytes say which one starts. everything that was in there stays where it was, **remove** cuts the end off again n every byte is like before
5. **switch to the original** swaps em back, **switch to** the custom one swaps em again. its only renames so it takes a second. u can also **play** either one straight from proteus without switching (not w an image, that starts the one thats on)

ur own xbe only ever gets a different name, nothing inside it changes. **remove** deletes the custom one n gives urs its name back, so ur back to stock. if the drive fills up or the power goes out halfway u still got ur original, if the power went right in the middle of a switch just open proteus again n it puts the name back

no proteus around? rename `default.xbe` to `online.xbe` n `default-original.xbe` to `default.xbe`, thats all it does. theres a `default-original.txt` in the folder that says the same

rips with a changed region, media flag or signature still work. if the xbe was modded some other way it says not supported n shows a code u can send whoever makes the recomp

## patches

720p, widescreen, 480p n more, made by other people for 400-something games. get [jays magic patches](https://github.com/JayYardley/Xbox-Magic-Patches-by-Jay) as a zip, put the zip in the `patches` folder, press the **black** button n flip em on or off per game. or press black twice with the cable in n proteus gets jays whole collection off his github itself (he said thats cool). only the ones that fit ur version show up, works in a `.cci` too, n all off puts the game back how it was. if a patch needs a config file it can get that too, https n all, n u pick where it goes. rocky5s `.pf` ones work too. none come with it, [docs/PATCHES.md](docs/PATCHES.md) has the rest

patches n custom versions go together, whichever u put in first: the dx one is a switch at the top of that games patches, 720p n widescreen n so on go on top of it. it always gets made fresh from ur own xbe. if two of em want the same bytes it says so n changes nothing

## back to stock (xcat)

**START** on the games list takes everything out of every game in one go n writes down what was in. then every xbe n image is byte for byte what u ripped. START again puts it all back in

do that before u run [xcat](https://consolemods.org/xcat). it sends in files it doesnt know, n a patched game is one it doesnt know. it cant tell a patched one from a rare one, so dont make the archive people sort that out

## the store

**right** on the games list (in pharos its START, store) opens [xboxhomebrew.store](https://xboxhomebrew.store): homebrew, apps, emulators n dashboards, straight onto the hard drive. no pc, no ftp

- pick one n it says wat it is, who made it n how big. **A** gets it, **X** takes another drive, hold **B** stops it
- it lands in `Games`, `Apps`, `Emulators` or `Dashboards` on that drive, so any dash finds it. if it came w a `_resources` pack the art n words go next to it
- new version out? it says so in the list. it goes over the old one, ur saves in there stay, n an `.ini` or `.cfg` u changed is still there w `.old` behind it
- stop halfway or the cable comes out? a new one is gone again, no half apps
- it never touches a folder it didnt make. somethin w that name there already? then urs stays n the new one is called `Name 2`
- everything comes over https, n every file in the zip gets checked while it unpacks
- bios n modchip stuff it only shows, that u flash from a pc

idea n store client before this one: [team resurgent](https://github.com/Team-Resurgent). their app still works, our copy of it is [XboxHomebrewStore-JR](https://github.com/JizzyRivers/XboxHomebrewStore-JR). nothin of its code is in here, this is written new for nxdk

## harbor, ur account

[harbor](https://harbor.xboxhomebrew.store) is the online side: friends, records, achievements n game nights. press the **white** button n then A, it shows 6 letters. type em in at [xboxhomebrew.store/account](https://xboxhomebrew.store/account/) n ur friends, records n the maps u send in are under ur name. once, for every game that has it. u dont need one to play.

linked, the white button also shows which friends r on n where, n **X** links ur discord: it shows a code for discord, n after that ur discord says when ur in nomad, pharos or a dx game. X again hides it. nomad n pharos tell harbor ur there while ur in them, 15 min without a button n ur gone. dont want that? switch it off on [the players page](https://xboxhomebrew.store/players/). not linked = it says nothin to nobody. wat linking does: [LINKING.md](https://github.com/JizzyRivers/xboxgames-online/blob/main/LINKING.md)

## the look n the tune

proteus was the old man of the sea in the odyssey. he knew everything but u had to grab him n hold on while he turned into a lion, a serpent, a leopard, a boar, water n a tree. so thats what he does when it has to unpack somethin. let go (hold B) n he gets away

- **Y** turns the music off n on, it remembers
- the tune is made live by the xbox, no sound file. its built on the song of seikilos, like 1900 years old, the oldest whole song anybody found
- everything u see gets drawn in code too, `src/proteus.c` is him, `src/screens.c` is the menus. u can see every screen on a pc w `test/preview.c`

## try it

```
./build.sh            out/launcher, thats nomad. copy that folder to E:\Apps n call it Proteus
./build.sh pharos     out/pharos, the dash
./build.sh test       out/ProteusTest.iso, has two fake games in it, good for xemu
python3 test/test.py  the tests, needs linux n gcc
```

builds r made at home, not by github. set `NXDK_DIR` to ur [nxdk](https://github.com/XboxDev/nxdk) n it uses that (on windows run it in msys2), without it it wants docker

`./release.sh` packs both zips w the games in em, straight from their own releases

building needs docker (or ur own [nxdk](https://github.com/XboxDev/nxdk), then just `make`)

## adding ur recomp

```
python3 tools/make_patch.py default.xbe my-custom.xbe us.rcp
```

put that n a small `recomp.ini` in `recomps/yourgame/`, done. [docs/FORMAT.md](docs/FORMAT.md) has the rest

## what dont work

- no network? it uses the network settings from the ms dashboard, not the ones from unleashx n friends. an ip by hand in there that dont fit the network ur on (like when ur laptop shares its wifi) gets skipped since 0.9.6, it asks for one then. says no internet? it shows the ip n the router it has, tell me those
- games still on a disc, they gotta be on the hard drive
- the updates come over https from the repo thats in the `recomp.ini`, n thats all that says theyre good. so only get the launcher from somewhere u trust, n only add repos u trust

the `.cci` format is from team resurgents [libCCI](https://github.com/Team-Resurgent/libCCI) docs, big thanks for writing that down. https is [BearSSL](https://www.bearssl.org) by thomas pornin, MIT, in `src/bearssl`

BSD-2-Clause or CC0, take ur pick. the letters are from [Archivo](https://github.com/Omnibus-Type/Archivo) n [Rakkas](https://github.com/zeynepakay/Rakkas), those are SIL OFL, see `fonts/`
