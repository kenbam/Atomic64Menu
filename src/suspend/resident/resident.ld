/* The code that stays with a game. Five pieces, each for its own place, see layout.h.
   The last one is either the panel, or state.c, which is used at other times. */

#include "layout.h"

OUTPUT_ARCH(mips)
ENTRY(panel_start)

SECTIONS {
    .watch WATCH_ADDRESS : { KEEP(*(.watch)) }
    .stub STUB_ADDRESS : { KEEP(*(.stub)) }
    .transfer TRANSFER_ADDRESS : { KEEP(*(.transfer)) }
    .guard UNCACHED_ADDRESS(GUARD_CART_ADDRESS) : { KEEP(*(.guard)) }
    .more STATE_MORE_ADDRESS : {
        *cpu_state.o(.text .text.*)
        *rcp_state.o(.text .text.* .rodata .rodata.*)
        *sound_speed.o(.text .text.*)
        *(.more)
        *(.more_data)
    }
    .panel PANEL_ADDRESS : {
        KEEP(*(.panel_start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        . = ALIGN(8);
        _gp = .;
        *(.sdata .sdata.* .srodata .srodata.*)
    }
    .panel_bss (NOLOAD) : {
        *(.bss .bss.* .sbss .sbss.* COMMON)
        stack_start = .;    /* What is left is the stack. tools/check_panel_stack.py says if it is enough. */
    }
    /DISCARD/ : { *(.MIPS.abiflags .reginfo .pdr .comment .gnu.attributes .mdebug.* .note.*) }
}

overlay_cart_address = DEFINED(state_is_new) ? STATE_CODE_CART_ADDRESS : PANEL_CART_ADDRESS;
overlay_cart_uncached = UNCACHED_ADDRESS(overlay_cart_address);

ASSERT(SIZEOF(.watch) <= WATCH_MAX_SIZE, "The code for the watch is too large")
ASSERT(SIZEOF(.stub) <= STUB_MAX_SIZE, "The exception handler is too large")
ASSERT(SIZEOF(.transfer) <= TRANSFER_MAX_SIZE, "The transfer code is too large")
ASSERT(SIZEOF(.guard) <= GUARD_MAX_SIZE, "The guard is too large")
ASSERT(SIZEOF(.more) <= STATE_MORE_SIZE, "The second part of the code for states is too large")
ASSERT(ADDR(.panel_bss) + SIZEOF(.panel_bss) <= PANEL_ADDRESS + PANEL_SIZE, "The panel is too large")
ASSERT(guard == UNCACHED_ADDRESS(GUARD_CART_ADDRESS), "The guard has to start here")
ASSERT(config == PANEL_ADDRESS + PANEL_CONFIG_OFFSET, "The menu writes the settings of the panel elsewhere")
