CC := wcc
LD := wcl

CFLAGS += -0 -bt=dos -os -ms -s -q
CFLAGS += -i=$(APP_INCLUDE_DIR)
CFLAGS += -i=$(CONFIG_NIO_INCLUDE_DIR)
CFLAGS += -i=$(PLATFORM_INCLUDE_DIR)
CFLAGS += -i=$(NIO_INCLUDE_DIR)
CFLAGS += -i=msdos/include
CFLAGS += -D__MSDOS__
CFLAGS += -DFNSVC_LIST_MAX_PAYLOAD=$(FNSVC_LIST_MAX_PAYLOAD)
# Small model: static data, stack and the near heap share one 64 KB segment, and
# PDCurses' initscr() takes about 28.5 KB of that heap (curscr, lastscr and stdscr
# at 8000 bytes each). The Slots/Browse/status windows need about 5.6 KB more.
# Share the app-store scratch with fnsvc's request buffer (as on the TRS-80) and
# size the text buffer for the 8 hosts MS-DOS keeps: 8 x (255 + newline) + NUL.
CFLAGS += -DFNSVC_SHARE_REQ_BUF -DCONFIG_NIO_TEXT_MAX=2560

LDFLAGS += -q -0 -bt=dos -ms

define compile_c
	$(CC) $(CFLAGS) -fo=$@ $<
endef

define link_program
	$(LD) $(LDFLAGS) $(EXTRA_PROGRAM_LDFLAGS) -fe=$@ $^
endef
