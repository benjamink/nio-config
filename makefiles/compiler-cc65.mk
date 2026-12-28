CC := cl65

ATARI_START_ADDRESS ?= 0x0C00
ATARI_LINK_CONFIG ?= makefiles/cc65-atari-nio.cfg
C64_LINK_CONFIG ?= makefiles/cc65-c64-nio.cfg
BBC_START_ADDRESS ?= 0x1900

# Without cc65's extra inlining (-Oi), which costs 0.4K on the BBC and 1.3K on the Atari.
CFLAGS += -Osr -O $(EXTRA_DEFS)
# Atari: static locals shrink the code by about 1.2K (the program has no
# recursion); the C stack is small to match.
ifeq ($(TARGET),atari)
CFLAGS += -Cl
endif
ifeq ($(TARGET),c64)
CFLAGS += -Cl -D__C64__=1 -D__CBM__=1
endif
# The compact launcher takes its screen, keyboard and hooks from compact_platform.h in the
# target's own folder (src/platform/compact/README.md).
ifneq ($(filter $(TARGET),atari c64),)
CFLAGS += --include-dir $(SRC_DIR)/platform/$(PLATFORM)
endif
ASMFLAGS += $(EXTRA_ASMDEFS)
CFLAGS += --include-dir $(APP_INCLUDE_DIR)
CFLAGS += --include-dir $(CONFIG_NIO_INCLUDE_DIR)
CFLAGS += --include-dir $(PLATFORM_INCLUDE_DIR)
CFLAGS += --include-dir $(TARGET_INCLUDE_DIR)
CFLAGS += --include-dir $(NIO_INCLUDE_DIR)
CFLAGS += -DFNSVC_LIST_MAX_PAYLOAD=$(FNSVC_LIST_MAX_PAYLOAD)
ASMFLAGS += -D FNSVC_LIST_MAX_PAYLOAD=$(FNSVC_LIST_MAX_PAYLOAD)

ifeq ($(TARGET),c64)
LDFLAGS += -t c64 --config $(C64_LINK_CONFIG)
else
LDFLAGS += -t $(TOOLCHAIN_TARGET)
endif
ifeq ($(TARGET),atari)
LDFLAGS += --config $(ATARI_LINK_CONFIG) --start-addr $(ATARI_START_ADDRESS)
else ifneq ($(filter $(TARGET),bbc master bbc-clib),)
LDFLAGS += --start-addr $(BBC_START_ADDRESS)
EXTRA_LINK_OBJS += $(FUJINET_NIO_LIB)/obj/$(TOOLCHAIN_TARGET)/platform/bbc/initenv.o
endif

define compile_c
	$(CC) -t $(TOOLCHAIN_TARGET) -c --create-dep $(@:.o=.d) --listing $(@:.o=.lst) $(CFLAGS) -o $@ $<
endef

define link_program
	$(CC) $(LDFLAGS) $(EXTRA_PROGRAM_LDFLAGS) --mapfile $(basename $@).map -Ln $(basename $@).lbl -o $@ $(filter-out %.cfg,$^) $(EXTRA_LINK_OBJS)
endef
