/* Linked for the place in the memory of the game that auto.h chose. */

#include "suspend/auto/auto.h"

OUTPUT_ARCH(mips)
ENTRY(auto_entry)

SECTIONS {
    .auto AUTO_RAM_ADDRESS : {
        KEEP(*(.auto_start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.* .sdata .sdata.* .bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(16);
    }
    /DISCARD/ : { *(.MIPS.abiflags .reginfo .pdr .comment .gnu.attributes .mdebug.* .note.*) }
}

ASSERT(SIZEOF(.auto) <= AUTO_RAM_SIZE, "The code of the test is too large")
