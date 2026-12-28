BUILD_DIR = build
ROOT = ../../..
include $(N64_INST)/include/n64.mk

N64_CFLAGS += -iquote $(ROOT)/src -iquote $(ROOT)/src/suspend/resident
ifdef AUTO
N64_CFLAGS += -DAUTO
endif
vpath %.c $(ROOT)/src/suspend/resident
vpath %.S $(ROOT)/src/boot

all: cart_memory.z64
$(BUILD_DIR)/cart_memory.elf: $(addprefix $(BUILD_DIR)/, main.o cart.o menu_start.o reboot.o)
cart_memory.z64: N64_ROM_TITLE = "Cart memory test"

clean:
	rm -rf $(BUILD_DIR) *.z64
.PHONY: all clean
-include $(wildcard $(BUILD_DIR)/*.d)
