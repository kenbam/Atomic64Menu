/* The code that stays with a game. Five pieces, each for its own place, see layout.h. */

#include "layout.h"

OUTPUT_ARCH(mips)
ENTRY(panel_start)

SECTIONS {
    .watch WATCH_ADDRESS : { KEEP(*(.watch)) }
    .stub STUB_ADDRESS : { KEEP(*(.stub)) }
    .transfer TRANSFER_ADDRESS : { KEEP(*(.transfer)) }
    .guard UNCACHED_ADDRESS(GUARD_CART_ADDRESS) : { KEEP(*(.guard)) }
    .panel PANEL_ADDRESS : {
        KEEP(*(.panel_start))
        *(.text .text.*)
        *(.rodata .rodata.* .panel_transfers)
        *(.data .data.* .sdata .sdata.*)
    }
    .panel_bss (NOLOAD) : {
        *(.bss .bss.* .sbss .sbss.* COMMON)
        KEEP(*(.panel_stack))
    }
    /DISCARD/ : { *(.MIPS.abiflags .reginfo .pdr .comment .gnu.attributes .mdebug.* .note.*) }
}

open_transfers_cart = open_transfers - PANEL_ADDRESS + UNCACHED_ADDRESS(PANEL_CART_ADDRESS);

ASSERT(SIZEOF(.watch) <= WATCH_MAX_SIZE, "The code for the watch is too large")
ASSERT(SIZEOF(.stub) <= STUB_MAX_SIZE, "The exception handler is too large")
ASSERT(SIZEOF(.transfer) <= TRANSFER_MAX_SIZE, "The transfer code is too large")
ASSERT(SIZEOF(.guard) <= GUARD_MAX_SIZE, "The guard is too large")
ASSERT(ADDR(.panel_bss) + SIZEOF(.panel_bss) <= PANEL_ADDRESS + PANEL_SIZE, "The panel is too large")
ASSERT(config == PANEL_ADDRESS + PANEL_CONFIG_OFFSET, "The menu writes the settings of the panel elsewhere")
