SHELL := /usr/bin/env bash
.DEFAULT_GOAL := all

TARGET ?= msdos
FUJINET_NIO_LIB ?= ../fujinet-nio-lib
FUJINET_NIO_DRIVER ?= ../fujinet-nio-driver
# cc65 checkout; BBC assembly includes its libsrc/bbc headers (oslib/os.inc).
CC65_HOME ?= ../cc65

include makefiles/targets.mk

FNSVC_LIST_MAX_PAYLOAD ?= 420
ifneq ($(filter $(TARGET),bbc master bbc-clib),)
FNSVC_LIST_MAX_PAYLOAD := 250
endif

SRC_DIR := src
APP_INCLUDE_DIR := include/common
CONFIG_NIO_INCLUDE_DIR := include
PLATFORM_INCLUDE_DIR := include/platform/$(PLATFORM)
TARGET_INCLUDE_DIR := include/target/$(TARGET)
NIO_INCLUDE_DIR := $(FUJINET_NIO_LIB)/include
BUILD_DIR ?= build
TARGET_BUILD_DIR ?= $(BUILD_DIR)/$(TARGET)

# Do not recreate the obsolete unprofiled Amiga output.  The repository
# Makefile supplies a named Workbench profile for public Amiga builds.
ifeq ($(TARGET),amiga)
ifeq ($(TARGET_BUILD_DIR),$(BUILD_DIR)/amiga)
$(error Amiga builds require TARGET_BUILD_DIR=build/amiga/wb13, wb31, or wb32; use `make amiga`)
endif
endif
OBJ_DIR := $(TARGET_BUILD_DIR)/obj
BIN_DIR := $(TARGET_BUILD_DIR)/bin
DISK_DIR := $(TARGET_BUILD_DIR)/disk

CONFIG_NIO_PROGRAMS := config-nio
SUPPORT_PROGRAMS_bbc := keycode
SUPPORT_PROGRAMS_master := keycode
SUPPORT_PROGRAMS := $(SUPPORT_PROGRAMS_$(TARGET))
PROGRAMS := $(CONFIG_NIO_PROGRAMS) $(SUPPORT_PROGRAMS)
PROGRAM_BINS := $(PROGRAMS:%=$(BIN_DIR)/%$(PROGRAM_EXT))

SUPPORT_OBJS := $(SUPPORT_PROGRAMS:%=$(OBJ_DIR)/$(SRC_DIR)/support/%.o)

ifeq ($(COMPILER_FAMILY),wcc)
include makefiles/compiler-wcc.mk
else ifeq ($(COMPILER_FAMILY),cc65)
include makefiles/compiler-cc65.mk
else ifeq ($(COMPILER_FAMILY),gcc)
include makefiles/compiler-gcc.mk
else ifeq ($(COMPILER_FAMILY),amigagcc)
include makefiles/compiler-amigagcc.mk
else
$(error Unknown compiler family '$(COMPILER_FAMILY)' for TARGET=$(TARGET))
endif

rwildcard=$(wildcard $(1)$(2)) $(foreach d,$(wildcard $(1)*),$(call rwildcard,$d/,$(2)))

CONFIG_NIO_EXTRA_SRC_DIRS_msdos := $(SRC_DIR)/platform/portable
CONFIG_NIO_EXTRA_SRC_DIRS_atari := $(SRC_DIR)/platform/compact
CONFIG_NIO_EXTRA_SRC_DIRS_c64 := $(SRC_DIR)/platform/compact
CONFIG_NIO_EXTRA_SRC_DIRS_linux := $(SRC_DIR)/platform/portable
CONFIG_NIO_EXTRA_SRC_DIRS := $(CONFIG_NIO_EXTRA_SRC_DIRS_$(TARGET))

CONFIG_NIO_SRC_DIRS := \
	$(SRC_DIR)/common \
	$(CONFIG_NIO_EXTRA_SRC_DIRS) \
	$(SRC_DIR)/platform/$(PLATFORM) \
	$(SRC_DIR)/target/$(TARGET)

CONFIG_NIO_SRCS := $(wildcard $(SRC_DIR)/*.c)
CONFIG_NIO_ASM_SRCS :=
$(foreach dir,$(CONFIG_NIO_SRC_DIRS),$(eval CONFIG_NIO_SRCS += $(call rwildcard,$(dir)/,*.c)))
$(foreach dir,$(CONFIG_NIO_SRC_DIRS),$(eval CONFIG_NIO_ASM_SRCS += $(call rwildcard,$(dir)/,*.s)))
CONFIG_NIO_SRCS := $(foreach src,$(CONFIG_NIO_SRCS),$(if $(findstring /support/,$(src)),,$(src)))
CONFIG_NIO_ASM_SRCS := $(foreach src,$(CONFIG_NIO_ASM_SRCS),$(if $(findstring /support/,$(src)),,$(src)))
# The splash loader is a separate executable with its own address map and
# Makefile; never link it into the main config-nio application.
CONFIG_NIO_SRCS := $(foreach src,$(CONFIG_NIO_SRCS),$(if $(findstring /splash/,$(src)),,$(src)))
CONFIG_NIO_ASM_SRCS := $(foreach src,$(CONFIG_NIO_ASM_SRCS),$(if $(findstring /splash/,$(src)),,$(src)))
# Amiga has its own main() and Intuition front end.  It links only the
# portable state/store/table/service layers, not the text UI loops, plus the
# platform-neutral app-store fnctl used by Linux.
CONFIG_NIO_EXTRA_SRCS_amiga := \
	$(SRC_DIR)/platform/portable/config_nio_state.c \
	$(SRC_DIR)/platform/portable/config_nio_store.c \
	$(SRC_DIR)/platform/portable/config_nio_tables.c \
	$(SRC_DIR)/platform/portable/config_nio_copy.c \
	$(SRC_DIR)/platform/portable/fnsvc.c \
	$(SRC_DIR)/platform/portable/fnsvc_disk_inspect.c \
	$(SRC_DIR)/platform/linux/fnctl.c \
	$(FUJINET_NIO_DRIVER)/amiga/common/fujinet_boot_config.c
CONFIG_NIO_SRCS += $(CONFIG_NIO_EXTRA_SRCS_$(TARGET))
# Atari and C64 share a full-screen front end (compact_app.c, with its own main) on
# a compact core (compact_core.c): the shared portable layer does not fit in 48K.
ifeq ($(TARGET),atari)
CONFIG_NIO_SRCS := $(filter-out $(SRC_DIR)/main.c,$(CONFIG_NIO_SRCS))
endif
ifeq ($(TARGET),amiga)
CONFIG_NIO_SRCS := $(filter-out $(SRC_DIR)/main.c,$(CONFIG_NIO_SRCS))
endif
ifeq ($(TARGET),c64)
CONFIG_NIO_SRCS := $(filter-out $(SRC_DIR)/main.c,$(CONFIG_NIO_SRCS))
endif
# MS-DOS has its own curses front end (config_nio_run in its config_nio_ui.c); it takes the
# portable state, store and service code, not the portable text screens.
ifeq ($(TARGET),msdos)
CONFIG_NIO_SRCS := $(filter-out $(SRC_DIR)/platform/portable/config_nio_ui.c $(SRC_DIR)/platform/portable/config_nio_browse.c,$(CONFIG_NIO_SRCS))
endif
# Both BBC targets use the smaller assembly mapping-mount wrapper.  Master
# shares the same BBC state API; its XRAM table selection does not change this
# wrapper's interface or storage requirements.
ifneq ($(filter $(TARGET),bbc master bbc-clib),)
CONFIG_NIO_SRCS := $(filter-out $(SRC_DIR)/platform/bbc/config_nio_state_bbc.c,$(CONFIG_NIO_SRCS))
CONFIG_NIO_ASM_SRCS := $(filter-out $(SRC_DIR)/platform/bbc/bbc_oscli.s,$(CONFIG_NIO_ASM_SRCS))
endif
ifeq ($(TARGET),bbc-clib)
# The clib ROM supplies bbc_exit_hook as part of its ABI.
CONFIG_NIO_ASM_SRCS := $(filter-out $(SRC_DIR)/platform/bbc/ui/config_nio_exit_hook.s,$(CONFIG_NIO_ASM_SRCS))
endif
# The Atari's assembly is linked in the order it always has been: compact_compose.s ahead of
# the screen routines (atari_dli.s, atari_scr_fast.s) and compact_view.s after them. The
# directory order puts compact_view.s first, which moves the code after setcursor by 0x165 bytes
# and the screen and view zero-page variables to other addresses, and the banked build then
# fails three tests in tests/atari/test_boot.py (the mount screen and the two OPTION boots,
# which time out). Why is not known: the display list ($0600) and the screen buffers do not
# move. Until it is, this order is the one that boots. The C64 takes the directory order.
ifeq ($(TARGET),atari)
CONFIG_NIO_ASM_SRCS := $(SRC_DIR)/platform/atari/atari_basicoff.s $(SRC_DIR)/platform/compact/compact_compose.s $(SRC_DIR)/platform/atari/atari_dli.s $(SRC_DIR)/platform/atari/atari_scr_fast.s $(SRC_DIR)/platform/compact/compact_view.s
endif
CONFIG_NIO_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(CONFIG_NIO_SRCS))
CONFIG_NIO_ASM_OBJS := $(patsubst %.s,$(OBJ_DIR)/%.o,$(CONFIG_NIO_ASM_SRCS))

# The banked build keeps shared UI/core code above the bank window.
ifeq ($(TARGET)-$(ATARI_BANKED),atari-1)
ATARI_LINK_CONFIG := makefiles/atari-banked/layout.cfg
ASMFLAGS += -D ATARI_BANKED=1
CFLAGS += -DCONFIG_NIO_BANKED
ATARI_HIGH_OBJS := $(OBJ_DIR)/src/platform/compact/compact_app.o $(OBJ_DIR)/src/platform/compact/compact_core.o $(OBJ_DIR)/src/platform/atari/atari_input.o
$(ATARI_HIGH_OBJS): CFLAGS += --code-name RESIDENT_HIGH
CONFIG_NIO_ASM_OBJS += $(OBJ_DIR)/atari-banked/bank_switch.o

$(OBJ_DIR)/atari-banked/bank_switch.o: src/atari-banked/bank_switch.s
	@mkdir -p $(dir $@)
	ca65 -t atari -o $@ $<
endif

# Some library calls are compiled here for the compact launcher, without cc65's inlining
# (the archive's -Osir), which makes them smaller. Those only one tab uses land in that tab's
# segment, which is what puts them in its bank in the banked build.
ifneq ($(filter $(TARGET),atari c64),)
COMPACT_SETUP_OBJS := $(addprefix $(OBJ_DIR)/nio-lib/,fn_wifi.o fn_wifi_adapter.o fn_fuji_info.o)
COMPACT_BROWSE_OBJS := $(addprefix $(OBJ_DIR)/nio-lib/,fn_file_copy.o fn_file_common.o)
# Used from more than one place, so they stay in memory that no bank switch hides.
COMPACT_SHARED_OBJS := $(addprefix $(OBJ_DIR)/nio-lib/,fn_appstore_common.o fn_appstore_read.o \
	fn_appstore_write.o fn_appstore_delete.o fn_slot_catalog_common.o fn_slot_catalog_get.o \
	fn_slot_catalog_put.o fn_disk_common.o fn_disk_mount.o)
COMPACT_LIB_OBJS := $(COMPACT_BROWSE_OBJS) $(COMPACT_SETUP_OBJS) $(COMPACT_SHARED_OBJS)
CONFIG_NIO_OBJS += $(COMPACT_LIB_OBJS)
COMPACT_LIB_SEGMENT = CODE
$(COMPACT_BROWSE_OBJS): COMPACT_LIB_SEGMENT = TAB_BROWSE
$(COMPACT_SETUP_OBJS): COMPACT_LIB_SEGMENT = TAB_SETUP

$(COMPACT_LIB_OBJS): $(OBJ_DIR)/nio-lib/%.o: $(FUJINET_NIO_LIB)/src/common/%.c
	@mkdir -p $(dir $@)
	$(CC) -t $(TOOLCHAIN_TARGET) -c --create-dep $(@:.o=.d) -O --code-name $(COMPACT_LIB_SEGMENT) --include-dir $(NIO_INCLUDE_DIR) -o $@ $<
endif

DEPENDS := $(SUPPORT_OBJS:.o=.d) $(CONFIG_NIO_OBJS:.o=.d)

ifneq ($(filter $(TARGET),bbc master bbc-clib),)
CONFIG_NIO_BBC_TEMPLATE_INPUTS := \
	bbc/assets/config-nio-templates/CNHOSTS \
	bbc/assets/config-nio-templates/CNBROW \
	bbc/assets/config-nio-templates/CNSLOTS \
	bbc/config_nio_layout.json \
	bbc/scripts/generate_config_nio_templates.py
CONFIG_NIO_BBC_GENERATED := \
	$(SRC_DIR)/platform/$(PLATFORM)/config_nio_template_data.s \
	$(SRC_DIR)/platform/$(PLATFORM)/config_nio_layout.h \
	$(SRC_DIR)/platform/$(PLATFORM)/config_nio_layout.inc

$(CONFIG_NIO_BBC_GENERATED): $(CONFIG_NIO_BBC_TEMPLATE_INPUTS)
	python3 bbc/scripts/generate_config_nio_templates.py

$(OBJ_DIR)/$(SRC_DIR)/platform/$(PLATFORM)/config_nio_template_data.o: $(CONFIG_NIO_BBC_GENERATED)
$(OBJ_DIR)/$(SRC_DIR)/platform/$(PLATFORM)/config_nio_template_decompress.o: $(CONFIG_NIO_BBC_GENERATED)
$(OBJ_DIR)/$(SRC_DIR)/platform/$(PLATFORM)/config_nio_ui.o: $(SRC_DIR)/platform/$(PLATFORM)/config_nio_layout.h
endif

ifeq ($(TARGET),msdos)
# PDCurses (https://github.com/wmcbrine/PDCurses) supplies <curses.h> and, built for
# MS-DOS small model, pdcurses.lib. There is no default location: say where it is.
ifndef PDCURSES_DIR
$(error PDCURSES_DIR is not set. Point it at a PDCurses checkout, e.g. PDCURSES_DIR=/path/to/PDCurses. See "MS-DOS" in README.md)
endif
ifeq ($(wildcard $(PDCURSES_DIR)/curses.h),)
$(error PDCURSES_DIR=$(PDCURSES_DIR) has no curses.h. See "MS-DOS" in README.md)
endif
PDCURSES_MSDOS_LIB ?= ../../build/pdcurses/msdos-small/pdcurses.lib
CONFIG_NIO_LIBS := $(PDCURSES_MSDOS_LIB)
CONFIG_NIO_DEPS := $(PDCURSES_MSDOS_LIB)
CFLAGS += -i=$(PDCURSES_DIR)
endif

ifneq ($(filter $(TARGET),bbc master bbc-clib),)
include makefiles/config-nio-bbc.mk
endif

.PHONY: all clean $(PROGRAMS)
.SECONDARY: $(SUPPORT_OBJS) $(CONFIG_NIO_OBJS) $(CONFIG_NIO_ASM_OBJS)

all: $(PROGRAM_BINS)

$(PROGRAMS): %: $(BIN_DIR)/%$(PROGRAM_EXT)

-include $(DEPENDS)

# Always ask the library's own (incremental) make to bring the archive up to
# date; an archive left from an older library checkout would otherwise be
# linked as-is and miss newly added functions.
$(NIO_LIB_FILE): FORCE
	$(MAKE) -C $(FUJINET_NIO_LIB) $(NIO_LIB_TARGET)

.PHONY: FORCE
FORCE:

$(OBJ_DIR)/%.o: %.c | $(OBJ_DIR)
	@mkdir -p $(dir $@)
	$(call compile_c)

$(OBJ_DIR)/%.o: %.s | $(OBJ_DIR)
	@mkdir -p $(dir $@)
	ca65 -t $(TOOLCHAIN_TARGET) $(ASMFLAGS) --listing $(@:.o=.lst) -I $(CC65_HOME)/libsrc/bbc -o $@ $<

$(BIN_DIR)/keycode$(PROGRAM_EXT): $(OBJ_DIR)/$(SRC_DIR)/support/keycode.o | $(BIN_DIR)
	$(call link_program)

ifeq ($(TARGET),atari)
$(BIN_DIR)/config-nio$(PROGRAM_EXT): $(ATARI_LINK_CONFIG)
endif
ifeq ($(TARGET),c64)
$(BIN_DIR)/config-nio$(PROGRAM_EXT): $(C64_LINK_CONFIG)
endif

$(BIN_DIR)/config-nio$(PROGRAM_EXT): $(CONFIG_NIO_OBJS) $(CONFIG_NIO_ASM_OBJS) $(CONFIG_NIO_DEPS) $(NIO_LIB_FILE) | $(BIN_DIR)
	$(call link_program)
ifeq ($(TARGET),atari)
	python3 scripts/check_atari_splash_layout.py $@ || { rm -f "$@"; exit 1; }
endif
ifeq ($(TARGET),c64)
	python3 scripts/check_c64_layout.py $@ $(C64_LINK_CONFIG) || { rm -f "$@"; exit 1; }
endif

ifneq ($(filter $(TARGET),bbc master bbc-clib),)
BBC_CONFIG_NIO_START_ADDRESS_bbc ?= 0x1900
BBC_CONFIG_NIO_START_ADDRESS_master ?= 0x0E00
BBC_CONFIG_NIO_START_ADDRESS_bbc-clib ?= 0x1900
BBC_CONFIG_NIO_HIMEM_bbc ?= 0x7C00
BBC_CONFIG_NIO_HIMEM_master ?= 0x8000
BBC_CONFIG_NIO_HIMEM_bbc-clib ?= 0x7C00
BBC_CONFIG_NIO_SHADOW_MODE_bbc ?= 0
BBC_CONFIG_NIO_SHADOW_MODE_master ?= 1
BBC_CONFIG_NIO_XRAM_TABLES_bbc ?= 0
BBC_CONFIG_NIO_XRAM_TABLES_master ?= 1
BBC_CONFIG_NIO_XRAM_TABLES_bbc-clib ?= 0
BBC_CONFIG_NIO_START_ADDRESS ?= $(BBC_CONFIG_NIO_START_ADDRESS_$(TARGET))
BBC_CONFIG_NIO_HIMEM ?= $(BBC_CONFIG_NIO_HIMEM_$(TARGET))
BBC_CONFIG_NIO_SHADOW_MODE ?= $(BBC_CONFIG_NIO_SHADOW_MODE_$(TARGET))
BBC_CONFIG_NIO_XRAM_TABLES ?= $(BBC_CONFIG_NIO_XRAM_TABLES_$(TARGET))
$(BIN_DIR)/config-nio$(PROGRAM_EXT): CFLAGS += -DCONFIG_NIO_EXTERNAL_TABLE_STATE
ifeq ($(BBC_CONFIG_NIO_SHADOW_MODE),1)
$(BIN_DIR)/config-nio$(PROGRAM_EXT): CFLAGS += -DCONFIG_NIO_BBC_SHADOW_MODE
endif
ifeq ($(BBC_CONFIG_NIO_XRAM_TABLES),1)
$(BIN_DIR)/config-nio$(PROGRAM_EXT): CFLAGS += -DCONFIG_NIO_BBC_XRAM_TABLES
$(CONFIG_NIO_ASM_OBJS): ASMFLAGS += -DCONFIG_NIO_BBC_XRAM_TABLES
endif
$(BIN_DIR)/config-nio$(PROGRAM_EXT): LDFLAGS := -t $(TOOLCHAIN_TARGET) --start-addr $(BBC_CONFIG_NIO_START_ADDRESS) -Wl -D,__HIMEM__=$(BBC_CONFIG_NIO_HIMEM)
endif

$(OBJ_DIR):
	mkdir -p $@

$(BIN_DIR):
	mkdir -p $@

$(DISK_DIR):
	mkdir -p $@

clean:
	rm -rf $(TARGET_BUILD_DIR)
