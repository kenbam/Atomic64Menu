PROJECT_NAME = menu
MENU_NAME := $(shell sed -n "s/^NAME = '\([^']*\)'.*/\1/p" tools/setup/project.py)

.DEFAULT_GOAL := all

SOURCE_DIR = src
ASSETS_DIR = assets
FILESYSTEM_DIR = filesystem
# RDP_CHECK=1 checks each command for the RDP, see .claude/skills/emulator-test. It needs all files built with it.
BUILD_DIR = $(if $(RDP_CHECK),build/rdp_check,build)
OUTPUT_DIR = output

MENU_VERSION ?= "Rolling release"
BUILD_TIMESTAMP = "$(shell TZ='UTC' date "+%Y-%m-%d %H:%M:%S %:z")"

N64_MK := $(firstword $(wildcard $(N64_INST)/include/n64.mk $(N64_INST)/n64.mk))
ifeq ($(N64_MK),)
$(error Could not find n64.mk under N64_INST='$(N64_INST)'. Expected '$(N64_INST)/include/n64.mk' or '$(N64_INST)/n64.mk')
endif
include $(N64_MK)

N64_ROM_SAVETYPE = none
N64_ROM_RTC = 1
N64_ROM_REGIONFREE = 1
N64_ROM_REGION = E

# Optional feature flags (uncomment to enable):
# N64_CFLAGS += -DFEATURE_AUTOLOAD_ROM_ENABLED   # Auto-load ROM on boot
# N64_CFLAGS += -DBETA_SETTINGS                   # Show experimental settings (PAL60, rumble, etc.)
# FEATURE_PERF_TRACE (make FLAGS=-DFEATURE_PERF_TRACE) logs heap use for soak tests

N64_CFLAGS += -MP -iquote $(SOURCE_DIR) -iquote $(ASSETS_DIR) -I $(SOURCE_DIR)/libs -isystem $(SOURCE_DIR)/libs/miniz -flto=auto -Wextra -Wno-unused-parameter $(FLAGS)
# The one of newlib without floating point, which saves 22 KB
N64_CFLAGS += -Dsscanf=siscanf

SRCS = \
	libdragon/rsp_rdpq.S \
	main.c \
	boot/boot.c \
	boot/cheat_engine.S \
	boot/cheats.c \
	boot/cic.c \
	boot/reboot.S \
	menu/rsp_mp3.S \
	flashcart/64drive/64drive_ll.c \
	flashcart/64drive/64drive.c \
	flashcart/async_file.c \
	flashcart/background_load.c \
	flashcart/background_read.c \
	flashcart/cart_memory.c \
	flashcart/file_seek.c \
	flashcart/flashcart_utils.c \
	flashcart/ed64/ed64_vseries.c \
	flashcart/ed64/ed64_xseries.c \
	flashcart/flashcart.c \
	flashcart/rom_preload.c \
	flashcart/sector_cache.c \
	flashcart/sc64/sc64_ll.c \
	flashcart/sc64/sc64.c \
	libs/libspng/spng/spng.c \
	libs/mini.c/src/mini.c \
	libs/miniz/miniz_tdef.c \
	libs/miniz/miniz_tinfl.c \
	libs/miniz/miniz_zip.c \
	libs/miniz/miniz.c \
	menu/actions.c \
	menu/attract_text.c \
	menu/bookkeeping.c \
	menu/card_walk.c \
	menu/cart_fill.c \
	menu/cart_load.c \
	menu/cheat_list.c \
	menu/cheat_order.c \
	menu/clip_player.c \
	menu/cartridge_model.c \
	menu/console_model.c \
	menu/console_parts.c \
	menu/disk_model.c \
	menu/drive_model.c \
	menu/game_model.c \
	menu/game_viewer.c \
	menu/launch_record.c \
	menu/launch_scene.c \
	menu/scene3d.c \
	menu/card_space.c \
	menu/card_tasks.c \
	menu/cover_pack.c \
	menu/disk_info.c \
	menu/disk_library.c \
	menu/disk_match.c \
	menu/disk_pairs.c \
	menu/discover_shelves.c \
	menu/block_image.c \
	menu/box_pack.c \
	menu/box_scans.c \
	menu/pack_ahead.c \
	menu/close_view.c \
	menu/canvas.c \
	menu/strips.c \
	menu/damage.c \
	menu/facts.c \
	menu/favorites.c \
	menu/font_file.c \
	menu/fonts.c \
	menu/game_name.c \
	menu/game_check.c \
	menu/game_type.c \
	menu/time_text.c \
	menu/hdmi.c \
	menu/library_check.c \
	menu/library_maker.c \
	menu/game_texts.c \
	menu/list_view.c \
	menu/library_index.c \
	menu/library_roll.c \
	menu/image_copy.c \
	menu/line_layout.c \
	menu/looks/cover_wait.c \
	menu/looks/list_window.c \
	menu/looks/look.c \
	menu/looks/look_atomic.c \
	menu/looks/look_cartridge.c \
	menu/looks/look_draw.c \
	menu/looks/look_friday.c \
	menu/looks/look_hue.c \
	menu/looks/look_label_lines.c \
	menu/looks/look_labels.c \
	menu/looks/look_poster.c \
	menu/looks/look_screens.c \
	menu/looks/look_text.c \
	menu/looks/poster_art.c \
	menu/looks/poster_type.c \
	menu/manual_cache.c \
	menu/manual_file.c \
	menu/manual_pages.c \
	menu/manuals.c \
	menu/menu.c \
	menu/menu_files.c \
	menu/browser_entry.c \
	menu/browser_grid.c \
	menu/browser_history.c \
	menu/folder_list.c \
	menu/name_blocks.c \
	menu/browser_search.c \
	menu/menu_bgm.c \
	menu/mp3_decoder.c \
	menu/mp3_filter.c \
	menu/mp3_player.c \
	menu/name_keyboard.c \
	menu/name_match.c \
	menu/native_image.c \
	menu/own_background.c \
	menu/path.c \
	menu/crash_dump.c \
	menu/crash_dump_wrap.S \
	menu/heartbeat.c \
	menu/perf_trace.c \
	menu/pad.c \
	menu/remote.c \
	menu/remote_buttons.c \
	menu/player_start.c \
	menu/player_tile.c \
	menu/players.c \
	menu/playtime.c \
	menu/playtime_months.c \
	menu/playtime_waiting.c \
	menu/png_decoder.c \
	menu/rom_mod.c \
	menu/read_ahead.c \
	menu/rom_byte_order.c \
	menu/rom_info.c \
	menu/rom_metadata.c \
	menu/screensaver.c \
	menu/screensaver_attract.c \
	menu/screensaver_dvd.c \
	menu/screensaver_gradient.c \
	menu/screensaver_mystify.c \
	menu/screensaver_pipes.c \
	menu/emulator_choice.c \
	menu/emulator_place.c \
	menu/emulator_save.c \
	menu/save_history.c \
	menu/save_copy.c \
	menu/save_path.c \
	menu/save_retry.c \
	menu/random_game.c \
	menu/settings.c \
	menu/song_file.c \
	menu/genesis_header.c \
	menu/snes_header.c \
	menu/sound.c \
	menu/start_menu.c \
	menu/start_tab.c \
	menu/suspended_game.c \
	menu/text_batch.c \
	menu/text_commands.c \
	menu/ui_clock.c \
	menu/pak_backup.c \
	menu/pak_banks.c \
	menu/pak_file_name.c \
	menu/pak_image.c \
	menu/pak_io.c \
	menu/virtual_pak.c \
	menu/wav64_file.c \
	menu/ui_components/background.c \
	menu/ui_components/boxart.c \
	menu/ui_components/common.c \
	menu/ui_components/context_menu.c \
	menu/ui_components/cover_move.c \
	menu/ui_components/file_info.c \
	menu/ui_components/file_list.c \
	menu/ui_components/launch.c \
	menu/ui_components/tabs.c \
	menu/usb_comm.c \
	menu/views/background_picker.c \
	menu/views/browser.c \
	menu/views/credits.c \
	menu/views/cheats.c \
	menu/views/discover.c \
	menu/views/error.c \
	menu/views/extract_file.c \
	menu/views/fault.c \
	menu/views/file_info.c \
	menu/views/history_favorites.c \
	menu/views/image_viewer.c \
	menu/views/text_viewer.c \
	menu/views/virtual_paks.c \
	menu/views/manual_viewer.c \
	menu/views/load_disk.c \
	menu/views/load_failure.c \
	menu/views/load_emulator.c \
	menu/views/load_rom.c \
	menu/views/music_player.c \
	menu/views/startup.c \
	menu/views/suspended.c \
	menu/views/system_info.c \
	menu/views/settings_editor.c \
	menu/views/rtc.c \
	menu/views/flashcart_info.c \
	menu/views/controller_pak.c \
	menu/views/older_saves.c \
	menu/views/pak_backups.c \
	menu/views/pak_file.c \
	menu/views/pak_ui.c \
	menu/views/players.c \
	menu/views/take_save.c \
	suspend/resident_code.S \
	suspend/state_file.c \
	suspend/suspend.c \
	suspend/tested_games.c \
	utils/blank_save.c \
	utils/config_names.c \
	utils/date_text.c \
	utils/fat_errors.c \
	utils/file_printf.c \
	utils/fs.c \
	utils/ini_file.c \
	utils/memory.c \
	utils/random_seed.c \
	utils/safe_file.c \
	utils/text_scan.c

# Stays with a running game, so it is linked on its own. See src/suspend/resident/resident.ld
RESIDENT_SRCS = \
	boot/reboot.S \
	suspend/resident/arm.c \
	suspend/resident/cart.c \
	suspend/resident/entry.S \
	suspend/resident/menu_start.c \
	suspend/resident/screen.c \
	suspend/resident/stub.S
PANEL_SRCS = \
	suspend/resident/controller.c \
	suspend/resident/panel.c
STATE_SRCS = \
	suspend/resident/cpu_state.S \
	suspend/resident/memory.c \
	suspend/resident/rcp_state.c \
	suspend/resident/sound_speed.c \
	suspend/resident/state.c

FONTS = \
	Firple-Bold.ttf

SOUNDS = \
	cursorsound.wav \
	back.wav \
	enter.wav \
	error.wav \
	insert.wav \
	pickup.wav \
	settings.wav \
	friday_cursorsound.wav \
	friday_enter.wav \
	friday_back.wav \
	friday_error.wav \
	friday_settings.wav

IMAGES = \
	attract_a_button.png

NIMAGES = \
	dvd_logo_builtin.nimg

$(FILESYSTEM_DIR)/attract_a_button.sprite: MKSPRITE_FLAGS+=-f RGBA32

OBJS = $(addprefix $(BUILD_DIR)/, $(addsuffix .o,$(basename $(SRCS))))
MINIZ_OBJS = $(filter $(BUILD_DIR)/libs/miniz/%.o,$(OBJS))
SPNG_OBJS = $(filter $(BUILD_DIR)/libs/libspng/%.o,$(OBJS))

# The source of RDK that is installed (the variables keep the names of libdragon, the scripts of the farm set them). A release (-DNDEBUG) only builds with the right one.
LIBDRAGON_DIR ?= libdragon
ifneq ($(findstring NDEBUG,$(FLAGS)),)
$(OBJS): | check-rdk
check-rdk:
	@sh tools/check_rdk.sh "$(LIBDRAGON_DIR)" "$(N64_INST)" $(LIBDRAGON_COMMIT)
.PHONY: check-rdk
endif
$(OBJS): | check-fatfs
check-fatfs:
	@sh tools/check_fatfs.sh "$(N64_AR)" "$(N64_GCCPREFIX_TRIPLET)readelf" "$(N64_LIBDIR)/libdragon.a"
.PHONY: check-fatfs
ifneq ($(wildcard $(LIBDRAGON_DIR)/src/rdpq/rdpq_font_internal.h),)
OBJS += $(BUILD_DIR)/menu/font_start_check.o
$(BUILD_DIR)/menu/font_start_check.o: N64_CFLAGS += -I $(LIBDRAGON_DIR)/src/rdpq
else
$(warning No source of RDK in '$(LIBDRAGON_DIR)', so the build doesn't compare its fonts. Set LIBDRAGON_DIR)
endif

ifdef RDP_CHECK
N64_CFLAGS += -DRDP_CHECK
OBJS += $(BUILD_DIR)/rdpq_debug.o
endif
# Takes the place of the file in libdragon.a. Its headers and the file itself are only in the source of RDK.
OBJS += $(BUILD_DIR)/libdragon/joypad_accessory.o $(BUILD_DIR)/libdragon/mixer.o

RESIDENT_DIR = $(BUILD_DIR)/resident
resident_objs = $(addprefix $(RESIDENT_DIR)/, $(addsuffix .o,$(basename $(1))))
RESIDENT_OBJS = $(call resident_objs,$(RESIDENT_SRCS) $(PANEL_SRCS) $(STATE_SRCS))
RESIDENT_PARTS = $(addprefix $(RESIDENT_DIR)/resident., watch stub transfer guard panel) $(addprefix $(RESIDENT_DIR)/state., panel more)

# After other flags, all objects are old.
$(shell mkdir -p $(BUILD_DIR); echo '$(FLAGS) $(RDP_CHECK)' | cmp -s - $(BUILD_DIR)/flags || echo '$(FLAGS) $(RDP_CHECK)' > $(BUILD_DIR)/flags)
$(OBJS): Makefile $(BUILD_DIR)/flags

DEPS = $(OBJS:.o=.d) $(RESIDENT_OBJS:.o=.d)

$(BUILD_DIR)/rdpq_debug.c: $(LIBDRAGON_DIR)/src/rdpq/rdpq_debug.c tools/emulator/rdpq_debug.patch
	@mkdir -p $(BUILD_DIR)
	@patch -s -r - -o $@.tmp $< tools/emulator/rdpq_debug.patch
	@mv $@.tmp $@

$(BUILD_DIR)/rdpq_debug.o: $(BUILD_DIR)/rdpq_debug.c
	@echo "    [CC] $<"
	@$(N64_CC) -c $(N64_CFLAGS) -MMD -w -I $(LIBDRAGON_DIR)/src -I $(LIBDRAGON_DIR)/src/rdpq -I $(LIBDRAGON_DIR)/src/rspq -o $@ $<

$(BUILD_DIR)/libdragon/joypad_accessory.c: $(LIBDRAGON_DIR)/src/joybus/joypad_accessory.c $(SOURCE_DIR)/libdragon/joypad_accessory.patch
	@mkdir -p $(dir $@)
	@patch -s -F0 -r - -o $@.tmp $< $(SOURCE_DIR)/libdragon/joypad_accessory.patch
	@mv $@.tmp $@

$(BUILD_DIR)/libdragon/joypad_accessory.o: $(BUILD_DIR)/libdragon/joypad_accessory.c
	@echo "    [CC] $<"
	@$(N64_CC) -c $(N64_CFLAGS) -MMD -Wno-implicit-fallthrough -I $(LIBDRAGON_DIR)/src -I $(LIBDRAGON_DIR)/src/joybus -o $@ $<

$(BUILD_DIR)/libdragon/mixer.c: $(LIBDRAGON_DIR)/src/audio/mixer.c $(SOURCE_DIR)/libdragon/mixer.patch
	@mkdir -p $(dir $@)
	@patch -s -F0 -r - -o $@.tmp $< $(SOURCE_DIR)/libdragon/mixer.patch
	@mv $@.tmp $@

$(BUILD_DIR)/libdragon/mixer.o: $(BUILD_DIR)/libdragon/mixer.c
	@echo "    [CC] $<"
	@$(N64_CC) -c $(N64_CFLAGS) -MMD -w -I $(LIBDRAGON_DIR)/src -I $(LIBDRAGON_DIR)/src/audio -o $@ $<

FILESYSTEM = \
	$(addprefix $(FILESYSTEM_DIR)/, $(notdir $(FONTS:%.ttf=%.font64))) \
	$(FILESYSTEM_DIR)/Firple-Bold-4MB.font64 \
	$(addprefix $(FILESYSTEM_DIR)/, $(notdir $(SOUNDS))) \
	$(addprefix $(FILESYSTEM_DIR)/, $(notdir $(IMAGES:%.png=%.sprite))) \
	$(addprefix $(FILESYSTEM_DIR)/, $(NIMAGES)) \
	$(FILESYSTEM_DIR)/in_game_panel.bin \
	$(FILESYSTEM_DIR)/build.txt

# Fonts and pictures of the looks. NAME:FONT:SIZE, and every name is another one than that of the font,
# because some names are reserved for the original files.
LOOK_FONTS = \
	store21:PassionOne-Bold:21 \
	store26:PassionOne-Bold:26 \
	store30:PassionOne-Bold:30 \
	label16:AlfaSlabOne-Regular:16 \
	pen24:GochiHand-Regular:24 \
	gel17:MPLUSRounded1c-Bold:17 \
	gel20:MPLUSRounded1c-Black:20 \
	gel26:MPLUSRounded1c-Black:26 \
	poster18:BarlowSemiCondensed-SemiBold:18 \
	poster22:BarlowCondensed-Bold:22 \
	poster26:Anton-Regular:26 \
	poster32:Anton-Regular:32

LOOK_IMAGES = \
	wood.png \
	glow.png \
	shell.png \
	parts.png \
	cartridge.png \
	letters.png

FILESYSTEM += \
	$(foreach f,$(LOOK_FONTS),$(FILESYSTEM_DIR)/$(firstword $(subst :, ,$(f))).font64) \
	$(addprefix $(FILESYSTEM_DIR)/, $(LOOK_IMAGES:%.png=%.sprite))

$(FILESYSTEM_DIR)/wood.sprite: MKSPRITE_FLAGS+=-f I8 --compress 1
$(FILESYSTEM_DIR)/glow.sprite: MKSPRITE_FLAGS+=-f I8 --compress 1
$(FILESYSTEM_DIR)/letters.sprite: MKSPRITE_FLAGS+=-f I4 --compress 1
$(FILESYSTEM_DIR)/shell.sprite: MKSPRITE_FLAGS+=-f I8 --compress 1
$(FILESYSTEM_DIR)/parts.sprite: MKSPRITE_FLAGS+=-f IA16 --compress 1
$(FILESYSTEM_DIR)/cartridge.sprite: MKSPRITE_FLAGS+=-f IA16 --compress 1

LOOK_GLYPHS = --range 20-7E --range A0-FF --range 2013-2026 --ellipsis 2026,1
# The ellipsis of M PLUS is at half height, as in Japanese.
MPLUS_GLYPHS = --range 20-7E --range A0-FF --range 2013-2022 --ellipsis 2E,3

define look_font
$(FILESYSTEM_DIR)/$(1).font64: $(ASSETS_DIR)/look/$(2).ttf $(wildcard $(N64_MKFONT) $(N64_MKFONT).exe)
	@echo "    [FONT] $$@"
	@mkdir -p $(BUILD_DIR)/look
	@cp "$$<" $(BUILD_DIR)/look/$(1).ttf
	@$(N64_MKFONT) --size $(3) $(4) --compress 1 -o $(FILESYSTEM_DIR) $(BUILD_DIR)/look/$(1).ttf
endef
$(foreach f,$(LOOK_FONTS),$(eval $(call look_font,$(word 1,$(subst :, ,$(f))),$(word 2,$(subst :, ,$(f))),$(word 3,$(subst :, ,$(f))),$(if $(findstring MPLUS,$(f)),$(MPLUS_GLYPHS),$(LOOK_GLYPHS)))))

$(FILESYSTEM_DIR)/%.sprite: $(ASSETS_DIR)/look/%.png $(wildcard $(N64_MKSPRITE) $(N64_MKSPRITE).exe)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $(MKSPRITE_FLAGS) -o $(dir $@) "$<"

# Code and fixed memory of a release build. With more than this, covers and manuals have no room without an Expansion Pak.
# Before raising it, run tools/emulator/memory_test.sh.
MEMORY_LIMIT = 1610000

# Without an Expansion Pak every KB of the program counts. Code that can be slow goes here if that saves 400 bytes or more.
SMALL_SRCS = \
	boot/cheats.c \
	boot/cic.c \
	libs/mini.c/src/mini.c \
	libs/miniz/miniz_zip.c \
	menu/bookkeeping.c \
	menu/box_scans.c \
	menu/pack_ahead.c \
	menu/browser_search.c \
	menu/card_space.c \
	menu/card_tasks.c \
	menu/card_walk.c \
	menu/cart_load.c \
	menu/cartridge_model.c \
	menu/cheat_list.c \
	menu/close_view.c \
	menu/console_model.c \
	menu/console_parts.c \
	menu/discover_shelves.c \
	menu/disk_info.c \
	menu/disk_library.c \
	menu/disk_pairs.c \
	menu/drive_model.c \
	menu/game_check.c \
	menu/game_model.c \
	menu/game_viewer.c \
	menu/launch_scene.c \
	menu/library_check.c \
	menu/library_index.c \
	menu/library_maker.c \
	menu/library_roll.c \
	menu/looks/look_cartridge.c \
	menu/manual_file.c \
	menu/name_keyboard.c \
	menu/pak_backup.c \
	menu/pak_banks.c \
	menu/pak_image.c \
	menu/pak_io.c \
	menu/player_start.c \
	menu/players.c \
	menu/playtime.c \
	menu/playtime_months.c \
	menu/rom_byte_order.c \
	menu/rom_info.c \
	menu/rom_metadata.c \
	menu/rom_mod.c \
	menu/save_history.c \
	menu/screensaver_attract.c \
	menu/screensaver_dvd.c \
	menu/screensaver_gradient.c \
	menu/screensaver_mystify.c \
	menu/screensaver_pipes.c \
	menu/settings.c \
	menu/suspended_game.c \
	menu/time_text.c \
	menu/ui_components/launch.c \
	menu/views/background_picker.c \
	menu/views/browser.c \
	menu/views/cheats.c \
	menu/views/controller_pak.c \
	menu/views/discover.c \
	menu/views/file_info.c \
	menu/views/flashcart_info.c \
	menu/views/history_favorites.c \
	menu/views/load_disk.c \
	menu/views/load_emulator.c \
	menu/views/load_rom.c \
	menu/views/manual_viewer.c \
	menu/views/music_player.c \
	menu/views/older_saves.c \
	menu/views/pak_backups.c \
	menu/views/pak_file.c \
	menu/views/pak_ui.c \
	menu/views/players.c \
	menu/views/rtc.c \
	menu/views/settings_editor.c \
	menu/views/suspended.c \
	menu/views/take_save.c \
	menu/views/text_viewer.c \
	menu/views/virtual_paks.c \
	menu/virtual_pak.c \
	suspend/state_file.c \
	suspend/suspend.c \
	suspend/tested_games.c \
	utils/date_text.c \
	utils/fs.c \
	utils/text_scan.c
$(addprefix $(BUILD_DIR)/, $(SMALL_SRCS:.c=.o)): N64_CFLAGS+=-Os
# Copies of functions in their callers and gaps for the instruction cache only pay off where most of the time goes.
# Without the gaps, the program is 21 KB smaller. Crash traces then need menu.elf.sym, because RDK finds functions by the gaps when it has no symbols.
FAST_OBJS = $(addprefix $(BUILD_DIR)/, flashcart/sector_cache.o flashcart/background_read.o libs/libspng/spng/spng.o \
	libs/miniz/miniz_tinfl.o menu/canvas.o menu/mp3_decoder.o menu/mp3_filter.o menu/scene3d.o menu/wav64_file.o menu/ui_components/background.o)
$(filter-out $(FAST_OBJS), $(OBJS)): N64_CFLAGS+=-fno-inline-functions -falign-functions=4 -falign-loops=1 -falign-jumps=1 -falign-labels=1

$(MINIZ_OBJS): N64_CFLAGS+=-Wno-unused-function -Wno-type-limits -fcompare-debug-second
$(SPNG_OBJS): N64_CFLAGS+=-DSPNG_USE_MINIZ -fcompare-debug-second
$(FILESYSTEM_DIR)/Firple-Bold.font64: MKFONT_FLAGS+=--compress 1 --outline 1 --size 15 --charset $(ASSETS_DIR)/fonts/charset.txt --ellipsis 2026,1

$(@info $(shell mkdir -p ./$(FILESYSTEM_DIR) &> /dev/null))

# The asset formats change with RDK, so convert again when its tools are newer.
$(FILESYSTEM_DIR)/%.font64: $(ASSETS_DIR)/fonts/%.ttf $(wildcard $(N64_MKFONT) $(N64_MKFONT).exe)
	@echo "    [FONT] $@"
	@$(N64_MKFONT) $(MKFONT_FLAGS) -o $(FILESYSTEM_DIR) "$<"

# Without the Japanese letters, which take too much memory for a console without an Expansion Pak.
$(FILESYSTEM_DIR)/Firple-Bold-4MB.font64: $(ASSETS_DIR)/fonts/Firple-Bold.ttf $(ASSETS_DIR)/fonts/charset_4mb.txt $(wildcard $(N64_MKFONT) $(N64_MKFONT).exe)
	@echo "    [FONT] $@"
	@mkdir -p $(BUILD_DIR)/font_4mb
	@$(N64_MKFONT) --compress 1 --outline 1 --size 15 --charset $(ASSETS_DIR)/fonts/charset_4mb.txt --ellipsis 2026,1 -o $(BUILD_DIR)/font_4mb "$<"
	@mv $(BUILD_DIR)/font_4mb/Firple-Bold.font64 $@

$(FILESYSTEM_DIR)/%.wav: $(ASSETS_DIR)/sounds/%.wav
	@echo "    [AUDIO] $@"
	@cp "$<" "$@"

$(FILESYSTEM_DIR)/%.sprite: $(ASSETS_DIR)/images/%.png $(wildcard $(N64_MKSPRITE) $(N64_MKSPRITE).exe)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $(MKSPRITE_FLAGS) -o $(dir $@) "$<"

$(FILESYSTEM_DIR)/dvd_logo_builtin.nimg: $(ASSETS_DIR)/screensaver/nintendo-logo-retro.png tools/sc64/menu_assets.sh
	@echo "    [NIMG] $@"
	@bash tools/sc64/menu_assets.sh screensaver-native "$<" "$@"

# tools/setup_card.py finds this in the ROM, where the program is compressed. Marks: see facts.h
$(FILESYSTEM_DIR)/build.txt: .FORCE
	@echo Menu build $(BUILD_TIMESTAMP), knows marks in trivia > $@

$(BUILD_DIR)/$(PROJECT_NAME).dfs: $(FILESYSTEM)

$(BUILD_DIR)/menu/views/credits.o: .FORCE
$(BUILD_DIR)/menu/menu.o $(BUILD_DIR)/menu/views/credits.o: N64_CFLAGS+=-DMENU_NAME='"$(MENU_NAME)"'
$(BUILD_DIR)/menu/views/credits.o: N64_CFLAGS+=-DMENU_VERSION=\"$(MENU_VERSION)\" -DBUILD_TIMESTAMP=\"$(BUILD_TIMESTAMP)\"

RESIDENT_FLAGS = -march=vr4300 -mtune=vr4300 -mabi=o64 -msoft-float -G0 -g -MMD -MP -iquote $(SOURCE_DIR) -iquote $(SOURCE_DIR)/suspend/resident

# PANEL_AUTO=1 builds a menu that tests the panel without a person, see tests/console/panel_auto. Never for a release:
# it starts games by itself. AUTO_FAULT=1 or 2 puts a game back with a mistake, which the test has to find.
# AUTO_FAULT=3 looks as if the game wrote to a Controller Pak when it is suspended. Then the test needs --pak-writes.
ifdef PANEL_AUTO
ifneq ($(findstring NDEBUG,$(FLAGS)),)
$(error PANEL_AUTO is not for a release)
endif
AUTO_FLAGS = -DPANEL_AUTO -DAUTO_FAULT=$(or $(AUTO_FAULT),0)
N64_CFLAGS += $(AUTO_FLAGS)
RESIDENT_FLAGS += $(AUTO_FLAGS)
# sum_memory() and sum_rest() in auto_ram.c, all else has its own stack
STACK_FLAGS = --calls 128
OBJS += $(BUILD_DIR)/suspend/auto/panel_auto.o $(BUILD_DIR)/suspend/auto/auto_blob.o
AUTO_OBJS = $(call resident_objs,suspend/auto/auto_entry.S suspend/auto/auto_ram.c suspend/resident/cart.c)
DEPS += $(AUTO_OBJS:.o=.d)

$(RESIDENT_DIR)/auto_ram.ld: $(SOURCE_DIR)/suspend/auto/auto_ram.ld $(SOURCE_DIR)/suspend/auto/auto.h
	@mkdir -p $(dir $@)
	@$(N64_CC) -E -P -x c -Umips -D__ASSEMBLER__ -iquote $(SOURCE_DIR) -o $@ $<
$(RESIDENT_DIR)/auto_ram.elf: $(RESIDENT_DIR)/auto_ram.ld $(AUTO_OBJS)
	@echo "    [LD] $@"
	@$(N64_LD) -T $< --gc-sections -Map=$(@:.elf=.map) -o $@ $(filter %.o,$^)
$(RESIDENT_DIR)/auto_ram.bin: $(RESIDENT_DIR)/auto_ram.elf
	@$(N64_OBJCOPY) -O binary -j .auto --set-section-flags .auto=alloc,load,contents $< $@
$(BUILD_DIR)/suspend/auto/auto_blob.o: $(RESIDENT_DIR)/auto_ram.bin
$(BUILD_DIR)/suspend/auto/auto_blob.o: N64_ASFLAGS += -Wa,-I$(RESIDENT_DIR)
endif

RESIDENT_CFLAGS = $(RESIDENT_FLAGS) -std=gnu17 -Os -ffreestanding -fno-tree-loop-distribute-patterns -fno-guess-branch-probability -ffunction-sections -Wall -Wextra -Werror

$(RESIDENT_DIR)/%.o: $(SOURCE_DIR)/%.c
	@mkdir -p $(dir $@)
	@echo "    [CC] $< (resident)"
	@$(N64_CC) -c $(RESIDENT_CFLAGS) -o $@ $<

# To fit into PANEL_SIZE. The variables of these are near $gp.
$(call resident_objs,$(addprefix suspend/resident/,screen.c panel.c controller.c)): RESIDENT_CFLAGS += -G64 -fno-move-loop-invariants -fno-tree-loop-im

$(RESIDENT_DIR)/%.o: $(SOURCE_DIR)/%.S
	@mkdir -p $(dir $@)
	@echo "    [AS] $< (resident)"
	@$(N64_CC) -c $(RESIDENT_FLAGS) -o $@ $<

$(RESIDENT_DIR)/resident.ld: $(SOURCE_DIR)/suspend/resident/resident.ld $(SOURCE_DIR)/suspend/resident/layout.h
	@mkdir -p $(dir $@)
	@$(N64_CC) -E -P -x c -Umips -o $@ $<

# The panel, and state.c in the same place
$(RESIDENT_DIR)/resident.elf: $(call resident_objs,$(RESIDENT_SRCS) $(PANEL_SRCS))
$(RESIDENT_DIR)/state.elf: $(call resident_objs,$(RESIDENT_SRCS) $(STATE_SRCS))
$(RESIDENT_DIR)/resident.elf $(RESIDENT_DIR)/state.elf: $(RESIDENT_DIR)/resident.ld
	@echo "    [LD] $@"
	@$(N64_LD) -T $< --gc-sections -Map=$(@:.elf=.map) -o $@ $(filter %.o,$^)
	@# A game keeps 64-bit values in registers
	@! command -v python3 > /dev/null || { python3 -B tools/check_panel_registers.py $@ && python3 -B tools/check_panel_transfers.py $@ && python3 -B tools/check_panel_stack.py $(STACK_FLAGS) $@; } || { rm $@; exit 1; }

$(filter $(RESIDENT_DIR)/resident.%,$(RESIDENT_PARTS)): $(RESIDENT_DIR)/resident.%: $(RESIDENT_DIR)/resident.elf
	@$(N64_OBJCOPY) -O binary -j .$* $< $@
$(filter $(RESIDENT_DIR)/state.%,$(RESIDENT_PARTS)): $(RESIDENT_DIR)/state.%: $(RESIDENT_DIR)/state.elf
	@$(N64_OBJCOPY) -O binary -j .$* $< $@

$(BUILD_DIR)/suspend/resident_code.o: $(RESIDENT_PARTS)
$(BUILD_DIR)/suspend/resident_code.o: $(SOURCE_DIR)/suspend/resident/letters.h
$(BUILD_DIR)/suspend/resident_code.o: N64_ASFLAGS += -Wa,-I$(RESIDENT_DIR)
$(FILESYSTEM_DIR)/in_game_panel.bin: $(BUILD_DIR)/suspend/resident_code.o
	@$(N64_OBJCOPY) -O binary -j .panel_file $< $@

# src/flashcart/sector_cache.c and flashcart.c
$(BUILD_DIR)/$(PROJECT_NAME).elf: N64_LDFLAGS += --wrap=disk_initialize --wrap=disk_read --wrap=disk_write --wrap=disk_ioctl
ifneq ($(findstring FEATURE_CRASH_DUMP,$(FLAGS)),)
$(BUILD_DIR)/menu/crash_dump_wrap.o: N64_ASFLAGS += -DFEATURE_CRASH_DUMP
$(BUILD_DIR)/$(PROJECT_NAME).elf: N64_LDFLAGS += --wrap=debug_assert_func_f --wrap=__rsp_crash
endif
$(BUILD_DIR)/$(PROJECT_NAME).elf: N64_LDFLAGS += --wrap=usb_initialize --wrap=usb_poll --wrap=usb_write
# Newlib has a second printf without floating point numbers. The full one does both, which saves 12 KB.
$(BUILD_DIR)/$(PROJECT_NAME).elf: N64_LDFLAGS += --defsym=_vfiprintf_r=_vfprintf_r --defsym=_svfiprintf_r=_svfprintf_r
# The functions that draw the 3D box in every frame stay together
$(BUILD_DIR)/$(PROJECT_NAME).elf: N64_LDFLAGS += --section-ordering-file=$(SOURCE_DIR)/hot_code.ld
$(BUILD_DIR)/$(PROJECT_NAME).elf: $(SOURCE_DIR)/hot_code.ld
# src/utils/fat_errors.c
$(BUILD_DIR)/$(PROJECT_NAME).elf: N64_LDFLAGS += $(addprefix --wrap=f_,open close read write lseek stat unlink mkdir rename utime)
$(BUILD_DIR)/$(PROJECT_NAME).elf: $(OBJS)

disassembly: $(BUILD_DIR)/$(PROJECT_NAME).elf
	@$(N64_OBJDUMP) -S $< > $(BUILD_DIR)/$(PROJECT_NAME).lst
.PHONY: disassembly

$(PROJECT_NAME).z64: N64_ROM_TITLE="$(MENU_NAME)"
$(PROJECT_NAME).z64: $(BUILD_DIR)/$(PROJECT_NAME).dfs

$(@info $(shell mkdir -p ./$(OUTPUT_DIR) &> /dev/null))

$(OUTPUT_DIR)/$(PROJECT_NAME).n64: $(PROJECT_NAME).z64
	@# src/flashcart/background_load.h: the rest of the cartridge memory is in use while the menu runs.
	@[ $$(wc -c < $<) -le 4194304 ] || { echo "The menu is larger than 4 MB"; rm $<; exit 1; }
	@used=$$($(N64_SIZE) $(BUILD_DIR)/$(PROJECT_NAME).elf | awk 'NR == 2 { print $$4 }'); \
	echo "    [SIZE] $$used of $(MEMORY_LIMIT) bytes"; \
	[ -n "$(FLAGS)$(RDP_CHECK)$(AUTO_FLAGS)" ] || [ "$$used" -le $(MEMORY_LIMIT) ] || { echo "The program takes too much memory for a console without an Expansion Pak, see MEMORY_LIMIT in the Makefile"; exit 1; }
	@# A game keeps 64-bit values in registers. cheat_early is where the handler of the game goes later.
	@! command -v python3 > /dev/null || python3 -B tools/check_handlers.py $(BUILD_DIR)/$(PROJECT_NAME).elf \
		0x800001A8 cheat_stub=0x80000190:cheat_stub_end cheat_early=0x80000120:cheat_early_end --leave 0x80000120 --jumps-leave || { rm $<; exit 1; }
	@! command -v python3 > /dev/null || N64_NM=$(N64_NM) python3 -B tools/check_hot_code.py $(BUILD_DIR)/$(PROJECT_NAME).elf $(SOURCE_DIR)/hot_code.ld || [ -n "$(FLAGS)$(RDP_CHECK)" ] || { rm $<; exit 1; }
	@mv $< $@

64drive: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
	@cp $< $(OUTPUT_DIR)/menu.bin
.PHONY: 64drive

ed64: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
	@cp $< $(OUTPUT_DIR)/OS64.v64
.PHONY: ed64

ed64-clone: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
	@cp $< $(OUTPUT_DIR)/OS64P.v64
.PHONY: ed64-clone

sc64: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
	@cp $< $(OUTPUT_DIR)/sc64menu.n64
.PHONY: sc64

all: $(OUTPUT_DIR)/$(PROJECT_NAME).n64 64drive ed64 ed64-clone sc64
.PHONY: all

clean:
	@rm -f ./$(FILESYSTEM)
	@find ./$(FILESYSTEM_DIR) -type d -empty -delete
	@rm -rf ./$(BUILD_DIR) ./$(OUTPUT_DIR)
.PHONY: clean

format:
	@find ./$(SOURCE_DIR) \
		-path \./$(SOURCE_DIR)/libs -prune \
		-o -iname *.c -print \
		-o -iname *.h -print \
		| xargs clang-format -i

run: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
ifeq ($(OS),Windows_NT)
	./localdeploy.bat
else
	./remotedeploy.sh
endif
.PHONY: run

run-debug: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
ifeq ($(OS),Windows_NT)
	./localdeploy.bat /d
else
	./remotedeploy.sh -d
endif
.PHONY: run-debug

run-debug-upload: $(OUTPUT_DIR)/$(PROJECT_NAME).n64
ifeq ($(OS),Windows_NT)
	./localdeploy.bat /du
else
	./remotedeploy.sh -du
endif
.PHONY: run-debug-upload

# test:
#   TODO: run tests

.FORCE:

-include $(DEPS)
