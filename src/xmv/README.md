# the xmv player

plays the videos that xbox dashboards use (`FolderArt.xmv`, `preview.xmv`): wmv2 pictures n xbox adpcm or plain sound. nothing in here knows about the xbox, it runs on a pc too (`test/xmv.c`)

**this folder has another license than the rest: LGPL 2.1 or later**, its in `LICENSE`. its made from [FFmpeg](https://ffmpeg.org) 6.1: `wmv2dec.c`, `wmv2.c`, `wmv2dsp.c`, `msmpeg4*.c`, `intrax8*.c`, `h263.c`, `h263dsp.c`, `simple_idct.c`, `mpegvideo*.c`, `adpcm.c` n `libavformat/xmv.c`. who wrote what is on top of each file. thank u, all of u

what changed: only what an xmv needs, no threads, tables are made at the start, n two at a time where that pays on a 733 mhz pentium 3. pictures come out the same as ffmpegs to the bit (22 videos n the one in `test`, `pattern.xmv`, that we made ourselves). the sound rounds a tiny bit different

| file | wat |
|---|---|
| `xmv.c` | the file: packets, sound, n the picture as rgb in any size |
| `wmv2.c` | the pictures |
| `x8.c` | the other kind of whole picture that some have (intrax8) |
| `transform.c`, `codes.c`, `tables.h` | the idct, the code tables n the numbers for em |

on a real xbox a 640x480 picture takes 10 to 12 ms n 3 more to show it small, so w 30 a second its a bit less than half the cpu
