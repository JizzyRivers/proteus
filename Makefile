# In nxdk: make NXDK_DIR=/path/to/nxdk. Without it: ./build.sh
# Proteus Nomad, the one that lives next to ur own dash. (pharos/ has the dash)
XBE_TITLE = "Proteus Nomad"
GEN_XISO = Nomad.iso
SRCS = $(CURDIR)/src/main.c $(CURDIR)/src/pads.c $(CURDIR)/src/recomp.c $(CURDIR)/src/image.c $(CURDIR)/src/sha256.c $(CURDIR)/src/files_xbox.c \
	$(CURDIR)/src/screens.c $(CURDIR)/src/proteus.c $(CURDIR)/src/draw.c $(CURDIR)/src/tune.c $(CURDIR)/src/sound_xbox.c \
	$(CURDIR)/src/linking.c $(CURDIR)/src/harbor.c $(CURDIR)/src/online/here.c $(CURDIR)/src/card.c $(CURDIR)/src/address.c $(CURDIR)/src/newest.c $(CURDIR)/src/update.c $(CURDIR)/src/patches.c $(CURDIR)/src/trainer.c $(CURDIR)/src/unzip.c $(CURDIR)/src/vcdiff.c $(CURDIR)/src/extras.c $(CURDIR)/src/shop.c $(CURDIR)/src/shopping.c $(CURDIR)/src/fetch.c $(CURDIR)/src/secure.c $(wildcard $(CURDIR)/src/bearssl/src/*/*.c) $(CURDIR)/src/online/link.c $(CURDIR)/src/online/monocypher/monocypher.c
NXDK_SDL = y
NXDK_NET = y
CFLAGS += -O2 -Wall
NXDK_CFLAGS += -I$(CURDIR)/src
# make DEV=192.168.x.y: that pc can look at the screen and press buttons (never in a release)
ifdef DEV
SRCS += $(CURDIR)/src/remote.c
NXDK_CFLAGS += -DDEV=$(DEV)
endif

$(CURDIR)/src/bearssl/%.obj: NXDK_CFLAGS += -I$(CURDIR)/src/bearssl/src -I$(CURDIR)/src/bearssl/inc -Wno-everything

include $(NXDK_DIR)/Makefile

$(CURDIR)/src/draw.obj: $(CURDIR)/src/letters.bin
