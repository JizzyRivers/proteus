# In nxdk: make NXDK_DIR=/path/to/nxdk. Without it: ./build.sh
XBE_TITLE = RecompLauncher
GEN_XISO = $(XBE_TITLE).iso
SRCS = $(CURDIR)/src/main.c $(CURDIR)/src/recomp.c $(CURDIR)/src/image.c $(CURDIR)/src/sha256.c $(CURDIR)/src/files_xbox.c
NXDK_SDL = y
CFLAGS += -O2 -Wall

include $(NXDK_DIR)/Makefile
