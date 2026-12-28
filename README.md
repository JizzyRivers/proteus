# proteus

same game, different shape. one app for ur og xbox that plays recomps n custom versions of games u already own. it finds ur own copy on the hard drive, builds the custom version right next to it, n lets u start either one

no game files in here n none get downloaded. u need ur own copy of the game, ripped to the hard drive

**heads up: brand new.** timesplitters co-op set up n played from it on a real xbox. unpacking `.cci` / `.iso` only ran in xemu so far

## games in it

| game | what u get | ur copy |
|---|---|---|
| timesplitters future perfect | [online story co-op](https://github.com/JizzyRivers/TSFP-Online) | US |

## how it works

1. looks thru E: F: G: (n up to N: on big drives) for games it knows, up to 3 folders deep, so `E:\Games\Whatever\default.xbe` is fine
   - `.cci` n `.iso` images work too, whole or split (`.1.cci`, `.2.cci`). it unpacks them to a normal folder first, once, so u need the room for it. the image stays as it is
   - it remembers what it found, press X to look again. if ur game isnt showing up it can look inside every single image, that takes a while
2. checks ur `default.xbe` is a version the recomp supports
3. **set up** makes the custom one from ur own xbe + a patch, n saves it in the same folder, like `online.xbe`
4. **play** starts it. both versions use the same game folder so nothing gets copied twice

ur own `default.xbe` never gets touched. **remove** deletes the custom one n ur back to stock. if the drive fills up or the power goes out halfway, whatever was there before is still there

rips with a changed region, media flag or signature still work. if the xbe was modded some other way it says not supported n shows a code u can send whoever makes the recomp

## ur account

press **Y** n it shows 6 letters, type em in at [xboxhomebrew.store/account](https://xboxhomebrew.store/account/). then custom maps u send in from a game are under ur name. once, for every game that has it. wat it does: [LINKING.md](https://github.com/JizzyRivers/xboxgames-online/blob/link/LINKING.md)

## try it

```
./build.sh            out/launcher, copy that folder to E:\Apps n call it Proteus
./build.sh test       out/ProteusTest.iso, has two fake games in it, good for xemu
python3 test/test.py  the tests, needs linux n gcc
```

`./release.sh` packs the zip w the games in it, straight from their own releases

building needs docker (or ur own [nxdk](https://github.com/XboxDev/nxdk), then just `make`)

## adding ur recomp

```
python3 tools/make_patch.py default.xbe my-custom.xbe us.rcp
```

put that n a small `recomp.ini` in `recomps/yourgame/`, done. [docs/FORMAT.md](docs/FORMAT.md) has the rest

## what dont work

- games still on a disc, they gotta be on the hard drive
- patches arent signed yet, so only get the launcher from somewhere u trust

the `.cci` format is from team resurgents [libCCI](https://github.com/Team-Resurgent/libCCI) docs, big thanks for writing that down

BSD-2-Clause or CC0, take ur pick
