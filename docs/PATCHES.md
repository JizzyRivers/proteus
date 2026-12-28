# patches from other people

720p, widescreen, 480p, 60 fps n so on. proteus dont come with any n dont download any, u put em in urself

1. get em on a pc:
   - [jays magic patches](https://github.com/JayYardley/Xbox-Magic-Patches-by-Jay), green **code** button, **download zip**. thats the big one, 600+
   - the `.pf` ones from rocky5s [xbmc4gamers](https://github.com/Rocky5/XBMC4Gamers)
2. put the whole `.zip` in the `patches` folder next to proteus. dont unpack it, lots of the names are too long for the xbox. loose `.jmp` n `.pf` files work too if the name fits (42 letters)
3. **black** button on the games list

it shows the games u got that theres patches for. open one, **A** turns a patch on or off, **X** puts em in, **START** plays. got hundreds of games? left n right jump to the next letter. ur dashboard starts the game like that from then on. all off n **X** again n the game is byte for byte what it was

works on normal folders n on `.cci` / `.iso`, no unpackin. a patched game is a custom version like any other in here: ur own xbe never gets changed (theres a second one, `patched.xbe`), so u need a few MB free

## what it checks

- a patch with a version code (the crc in a `.jmp`) only shows up if ur xbe is exactly that version
- one without a code has to find the bytes it wants to change. if thats just a few bytes, they can only be in there once
- **only some of it fits** means most of the bytes were found but not all. some patches cover a few versions of a game at once so that can be fine
- bytes at a fixed spot n no code to check with? no way to know, so it stays out
- two patches that wanna change the same bytes: it says which ones n changes nothing
- parts the maker left off (`[-]`) get their own switch under the patch, off till u say so

- **needs more files, see its page**: whoever made it says u gotta put a config file or another patched xbe next to it. look it up on [jayxbox.com](https://www.jayxbox.com)

n what it leaves out: patches for another xbe than `default.xbe` (some games start a second one), patches that rename or change other files of the game, or make the xbe longer in the middle

## heads up

- **720p** can need an xbox w 128 MB. it says so if urs has 64
- patched games online: insignia dont want modded xbes, u can get banned. turn em off before u play there
- one custom version per game at a time in an image. put patches in where a recomp was n the recomp goes out, just set it up again to swap
- if a patch makes a game crash thats between the patch n the game, turn it off

## for the curious

what is on is in `proteus-patches.txt` in the games folder: size n sha-256 of the xbe it made, then the patches. the switches get put in from ur own xbe every time, never on top of each other. `src/patches.c` is all of it

big thanks to jay yardley n everybody whos name is on a patch in there, n rocky5
