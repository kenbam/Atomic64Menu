# auto_ram.c, linked for its place in a game

.section .rodata.auto_blob, "a", %progbits
    .balign 16
.global auto_blob
auto_blob:
    .incbin "auto_ram.bin"
    .balign 16
.global auto_blob_end
auto_blob_end:
