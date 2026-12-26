# make IPL3_ROM=a game with CIC 6102, as .z64
BUILD_DIR = build
ROOT = ../../..
include $(N64_INST)/include/n64.mk

N64_CFLAGS += -iquote $(ROOT)/src
GAME_CFLAGS = -march=vr4300 -mabi=o64 -G0 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-pic -mno-abicalls -Wall -Wextra
BOOT = $(addprefix $(BUILD_DIR)/, boot.o cheats.o cic.o cheat_engine.o reboot.o)
ROMS = all_codes late_vectors clear_memory no_cheats
late_vectors_FLAGS = -DLATE_VECTORS
clear_memory_FLAGS = -DCLEAR_MEMORY
no_cheats_FLAGS = -DNO_CHEATS

all: $(ROMS:=.z64)

vpath %.c $(ROOT)/src/boot
vpath %.S $(ROOT)/src/boot

define ROM
$(BUILD_DIR)/$(1)_game.z64: game.S game.c game.ld make_game.py
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(GAME_CFLAGS) $($(1)_FLAGS) -nostdlib -T game.ld -o $(BUILD_DIR)/$(1)_game.elf game.S game.c
	$(N64_OBJCOPY) -O binary $(BUILD_DIR)/$(1)_game.elf $(BUILD_DIR)/$(1)_game.bin
	python3 make_game.py $(BUILD_DIR)/$(1)_game.bin $(IPL3_ROM) $$@
$(BUILD_DIR)/$(1)_data.o: game_data.S $(BUILD_DIR)/$(1)_game.z64
	$(N64_CC) $(N64_ASFLAGS) -DGAME='"$(BUILD_DIR)/$(1)_game.z64"' -c -o $$@ $$<
$(BUILD_DIR)/$(1)_starter.o: starter.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) $($(1)_FLAGS) -c -o $$@ $$<
$(BUILD_DIR)/$(1).elf: $(BUILD_DIR)/$(1)_starter.o $(BUILD_DIR)/$(1)_data.o $(BOOT)
$(1).z64: N64_ROM_TITLE = "Cheat test"
endef
$(foreach rom,$(ROMS),$(eval $(call ROM,$(rom))))

clean:
	rm -rf $(BUILD_DIR) *.z64
.PHONY: all clean
