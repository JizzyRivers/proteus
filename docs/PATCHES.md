# patches from other people

720p, widescreen, 480p, 60 fps n so on. none come with proteus. got the cable in? press **black** on the games list n **black** again, it gets [jays magic patches](https://github.com/JayYardley/Xbox-Magic-Patches-by-Jay) straight from his github (he said thats cool). do that again whenever u want the newest ones. or put em in urself:

1. get em on a pc:
   - [jays magic patches](https://github.com/JayYardley/Xbox-Magic-Patches-by-Jay), green **code** button, **download zip**. thats the big one, 600+
   - the `.pf` ones from rocky5s [xbmc4gamers](https://github.com/Rocky5/XBMC4Gamers)
2. put the whole `.zip` in the `patches` folder next to proteus. dont unpack it, lots of the names are too long for the xbox. loose `.jmp` n `.pf` files work too if the name fits (42 letters)
3. **black** button on the games list

it shows the games u got that theres patches for. open one, **A** turns a patch on or off, **X** puts em in, **START** plays. got hundreds of games? hold **L** or **R** to fly thru the list (works in every long list), left n right jump to the next letter. ur dashboard starts the game like that from then on. all off n **X** again n the game is byte for byte what it was

works on normal folders n on `.cci` / `.iso`, no unpackin. a patched game is a custom version like any other in here: ur own xbe never gets changed (theres a second one, `patched.xbe`), so u need a few MB free

## with a dx version

got a recomp for that game? then its a switch at the top of the list, n the patches go on top of it. dont matter which u put in first. **remove** on the recomp leaves the patches in, all patches off leaves the recomp in. two of em want the same bytes, or a patch counts on where the xbe ends: it says so n nothing changes

## crystal edition

[jays crystal edition](https://github.com/JayYardley/GTA-Vice-City-Crystal-Edition) for vice city is on the games list, not in here. widescreen n stuff for vice city still goes on top of it if they fit

## what it checks

- a patch with a version code (the crc in a `.jmp`) only shows up if ur xbe is exactly that version
- the ones that dont fit are at the bottom, greyed out. go on one n it says what version its for n what version urs is
- one without a code has to find the bytes it wants to change. if thats just a few bytes, they can only be in there once
- **only some of it fits** means most of the bytes were found but not all. some patches cover a few versions of a game at once so that can be fine
- bytes at a fixed spot n no code to check with? no way to know, so it stays out
- two patches that wanna change the same bytes: it says which ones n changes nothing
- parts the maker left off (`[-]`) get their own switch under the patch, off till u say so

- **needs more files, see its page**: whoever made it says u gotta put something next to it. look it up on [jayxbox.com](https://www.jayxbox.com)

## games with more than one xbe

some games start a second xbe, like `bond.xbe` in agent under fire or the 9 of top spin. theres patches for those too n they go in the right one, or in all of em at once. it says **goes in bond.xbe** under it. works the same in a `.cci` / `.iso`

in a normal folder ur own one is called `bond-original.xbe` while the patch is in, all off gives it its name back. the version code has to be the one of that xbe, or for a patch thats only for a second xbe the one of an untouched `default.xbe` from the same disc

n what it leaves out: patches that make one more xbe to put next to the game, patches that rename or change other files of the game, or make the xbe longer in the middle

## files a patch needs

some need a config file or a couple files of their own, like the halo 2 hd ones. if the maker put a link to a `.ini`, `.cfg` or `.zip` in there, **black** gets it, cable in. a zip shows whats in it n u pick one or all of it

then theres a file browser for where it goes. if the game already has a file like that it starts right there, just press **X**. in a normal folder what it replaced gets `.old` behind its name. for a `.cci` or `.iso` u pick a folder inside the image: the file waits in a `proteus-files` folder next to it n goes in together with the patch, comes out together too. dont want it no more? delete it out of `proteus-files` n put the patches in again

https works, github too. it checks the certificate of the site like a browser does, n if thats no good it gets nothing. a plain http link is still plain http, nobody can promise nothing messed with that one on the way. it only gets the kinds above, never an xbe. a site that only does tls 1.3, or a link to a page n not a file: use a pc

is the clock of ur xbox way behind? thats fine. way ahead n it says the certificate is over, set the clock

## title updates

`Halo 2 update` n stuff like that in the list is a title update in `E:\\TDATA`. the game starts it by itself, so theres no play on it. **careful: insignia uses those, take the patches out before u go online**

## heads up

- **720p** can need an xbox w 128 MB. it says so if urs has 64
- patched games online: insignia dont want modded xbes, u can get banned. turn em off before u play there
- playin a dx game online w patches in: everybody in the room should have the same ones in. a patch can change how the game runs n then the two xboxes dont agree no more
- runnin xcat? press **START** on the games list first, that takes everything out of every game. START again puts it back. configs n stuff u got for a patch stay where they are, thats the `proteus-files` folder n the files with `.old` next to em
- if a patch makes a game crash thats between the patch n the game, turn it off

## for the curious

what is on is in `proteus-patches.txt` in the games folder: size n sha-256 of the xbe it made, then the patches. the last number on the first line is the recomp under em, if theres one. the switches get put in from ur own xbe every time, never on top of each other. `src/patches.c` is all of it

big thanks to jay yardley n everybody whos name is on a patch in there, n rocky5
