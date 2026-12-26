ENTRY(game_main)
SECTIONS {
    . = 0x80000400;
    .all : { *(.start) *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(16); LONG(0) LONG(0) LONG(0) LONG(0) }
    late_load = LOADADDR(.late);
    .late 0x80180000 : AT(ADDR(.all) + SIZEOF(.all) + 2) { late_start = .; *(.late) late_end = .; }
    /DISCARD/ : { *(.MIPS*) *(.reginfo) *(.pdr) *(.comment) *(.gnu*) *(.mdebug*) *(.note*) }
}
