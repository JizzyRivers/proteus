# xbox-recomp-launcher

one app for ur og xbox that plays recomps n custom versions of games u already own. it finds ur own copy on the hard drive, builds the custom version right next to it, n lets u start either one

no game files in here n none get downloaded. u need ur own copy of the game, ripped to the hard drive

**heads up: brand new.** the patching part is tested to death on a pc, the app itself hasnt been on a real xbox yet

## how it works

1. looks thru E: F: G: (n up to N: on big drives) for games it knows, up to 3 folders deep, so `E:\Games\Whatever\default.xbe` is fine
2. checks ur `default.xbe` is a version the recomp supports
3. **set up** makes the custom one from ur own xbe + a patch, n saves it in the same folder, like `online.xbe`
4. **play** starts it. both versions use the same game folder so nothing gets copied twice

ur own `default.xbe` never gets touched. **remove** deletes the custom one n ur back to stock. if the drive fills up or the power goes out halfway, whatever was there before is still there

rips with a changed region, media flag or signature still work. if the xbe was modded some other way it says not supported n shows a code u can send whoever makes the recomp

## try it

```
./build.sh            out/launcher, copy that folder to E:\Apps
./build.sh test       out/RecompLauncherTest.iso, has a fake game in it, good for xemu
python3 test/test.py  the tests, needs linux n gcc
```

building needs docker (or ur own [nxdk](https://github.com/XboxDev/nxdk), then just `make`)

## adding ur recomp

```
python3 tools/make_patch.py default.xbe my-custom.xbe us.rcp
```

put that n a small `recomp.ini` in `recomps/yourgame/`, done. [docs/FORMAT.md](docs/FORMAT.md) has the rest

## what dont work

- games still on a disc or in an iso. has to be a folder on the hard drive
- patches arent signed yet, so only get the launcher from somewhere u trust

BSD-2-Clause or CC0, take ur pick
