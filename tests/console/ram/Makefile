BUILD_DIR = build
include $(N64_INST)/include/n64.mk

all: ram.z64
$(BUILD_DIR)/ram.elf: $(BUILD_DIR)/main.o
ram.z64: N64_ROM_TITLE = "Memory test"

clean:
	rm -rf $(BUILD_DIR) *.z64
.PHONY: all clean
-include $(wildcard $(BUILD_DIR)/*.d)
