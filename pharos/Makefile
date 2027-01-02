# Proteus Pharos, the dashboard. In nxdk: make NXDK_DIR=/path/to/nxdk, in this folder
S = $(CURDIR)/../src
XBE_TITLE = "Proteus Pharos"
GEN_XISO = Pharos.iso
SRCS = $(S)/dash.c $(S)/pads.c $(S)/pharos.c $(S)/pottery.c $(S)/skin.c $(S)/manager.c $(S)/settings.c $(S)/console.c $(S)/card.c $(S)/address.c $(S)/mods.c $(S)/recomp.c $(S)/image.c $(S)/sha256.c $(S)/newest.c $(S)/update.c $(S)/renewal.c $(S)/patches.c $(S)/trainer.c $(S)/unzip.c $(S)/vcdiff.c $(S)/shop.c $(S)/shopping.c $(S)/fetch.c $(S)/secure.c $(wildcard $(S)/bearssl/src/*/*.c) $(S)/harbor.c $(S)/online/here.c $(S)/online/link.c $(S)/online/monocypher/monocypher.c $(S)/ftp.c $(CURDIR)/sockets.c $(CURDIR)/buffers.c $(CURDIR)/checksum.c $(S)/fast.c $(S)/library.c $(S)/films.c $(S)/movie.c $(S)/artwork.c $(S)/artist.c $(wildcard $(S)/xmv/*.c) $(S)/about.c $(S)/emulator.c $(S)/draw.c $(CURDIR)/family.c $(S)/files_xbox.c
NXDK_SDL = y
NXDK_NET = y
CFLAGS += -O2 -Wall
NXDK_CFLAGS += -I$(S) -I$(NXDK_DIR)/lib/net/lwip/src -I$(NXDK_DIR)/lib/net/nvnetdrv -DMEMP_NUM_NETCONN=48 -DLWIP_DISABLE_MEMP_SANITY_CHECKS=1
# make DEV=192.168.x.y: that pc can look at the screen and press buttons (never in a release)
ifdef DEV
SRCS += $(S)/remote.c
NXDK_CFLAGS += -DDEV=$(DEV)
endif

$(S)/bearssl/%.obj: NXDK_CFLAGS += -I$(S)/bearssl/src -I$(S)/bearssl/inc -Wno-everything

include $(NXDK_DIR)/Makefile

$(S)/draw.obj: $(S)/letters.bin
