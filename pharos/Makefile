# Proteus Pharos, the dashboard. In nxdk: make NXDK_DIR=/path/to/nxdk, in this folder
S = $(CURDIR)/../src
XBE_TITLE = "Proteus Pharos"
GEN_XISO = Pharos.iso
SRCS = $(S)/dash.c $(S)/pads.c $(S)/pharos.c $(S)/pottery.c $(S)/ftp.c $(CURDIR)/sockets.c $(CURDIR)/buffers.c $(CURDIR)/checksum.c $(S)/fast.c $(S)/library.c $(S)/about.c $(S)/emulator.c $(S)/draw.c $(CURDIR)/family.c $(S)/files_xbox.c
NXDK_SDL = y
NXDK_NET = y
CFLAGS += -O2 -Wall
NXDK_CFLAGS += -I$(S) -I$(NXDK_DIR)/lib/net/lwip/src -I$(NXDK_DIR)/lib/net/nvnetdrv -DMEMP_NUM_NETCONN=48 -DLWIP_DISABLE_MEMP_SANITY_CHECKS=1
# make DEV=192.168.x.y: that pc can look at the screen and press buttons (never in a release)
ifdef DEV
SRCS += $(S)/remote.c
NXDK_CFLAGS += -DDEV=$(DEV)
endif

include $(NXDK_DIR)/Makefile

$(S)/draw.obj: $(S)/letters.bin
