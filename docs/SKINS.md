# make a skin for pharos

a skin is a folder w a `skin.txt` in it. thats it, no xml, no texture packer, no compiler

1. ftp in, go to pharos' own folder, `skins`
2. copy `my skin`, call it whatever u want (42 letters most)
3. on the xbox: START, settings, skin, left or right till its urs
4. change somethin in `skin.txt`, save it back over ftp. pharos sees that n puts it on right away. no restart

did somethin wrong? it says which line, n keeps goin w the rest

every line can be left out, then its like the clay one that comes with it. so a skin that only changes one color is one line

## all of it

```
# make ur own: copy this folder, change something, save it. pharos shows it right away.
# every line can be left out, then its like the clay one. a line with # does nothing.

name = my skin
by = me

# ---- colors, like in html
# the dark side w the list on it
glaze = 1D1512
# the side w the picture
clay = C8723F
# behind the buttons at the bottom, n the words there
foot = 120C0A
foot_words = F1E4CB
# words on the glaze
light = F1E4CB
shade = C9AE8E
quiet = A88B76
# the pots, the frame n the words on the picked line
ink = 1E1512
# words on the clay
clay_words = 1E1512
clay_red = 5E1A10
clay_quiet = 4A2A1A
# the white of the eye
eye = F1E4CB
# the picked line, n the letters of the buttons
pick = E58B4E
# the dot of a favourite
red = 8E2F1F

# ---- yes or no
# the list on the right
flip = no
# the lines of the potters wheel in the clay
grain = yes
# the two lines between glaze n clay
lines = yes
# the vine n the eye around the box art
vine = yes

# ---- what goes around every shelf
# waves leaves rays meander tongues dots teeth lotus
border.recent = waves
border.favourites = leaves
border.everything = rays
border.games = meander
border.emulators = tongues
border.homebrew = dots
border.openbor = teeth
border.apps = lotus

# ---- the pot for a thing without a picture: amphora cup jug mixer oil
pot.games = amphora
pot.emulators = cup
pot.homebrew = jug
pot.openbor = mixer
pot.apps = oil

# ---- call the shelves something else
#words.games = the vault

# ---- pictures: put a png in this folder n its used, nothing to write here
#  back.png          640x480, behind everything
#  back_games.png    the same for one shelf (recent favourites everything games
#                    emulators homebrew openbor apps)
#  logo.png          up to 320x64, not the pharos words
#  row.png           up to 340x27, the picked line
#  frame.png         up to 240x330, over the box art (that is 200x283 in the middle)
#  pot_games.png     up to 240x300, for games without a picture (n pot_emulators ...)
```

colors r like in html, 6 letters n numbers. the ones on the light side (`clay_words`, `ink` ...) have to be readable on `clay`, the others on `glaze`

## pictures

all png, all optional, see-through works. too big n it says so n leaves it out. a `back.png` goes behind everything, so put the light n dark side in there urself if u want em, or dont

`row.png` n `frame.png` go over the drawn ones. `flip = yes` puts the list on the right, then the picture side is on the left

## see it on a pc first

```
test/preview_pharos.c
```

draws every screen w ur skin into pngs: `preview -skin "pharos/skins/night" out somefolder`. what u need to build it is at the top of the file

## send it in

made a nice one? pull request w the folder in `pharos/skins`. only pictures u made or r allowed to share, no game art
