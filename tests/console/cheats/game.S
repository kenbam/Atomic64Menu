# The start of the test game and its exception handler. They do what libultra does, because the cheat engine looks for that.
.set noreorder
.set noat

.section .start, "ax"
    la $sp, 0x803FFFF0
    j game_main
    nop

#ifdef LATE_VECTORS
.section .late, "ax"
#else
.text
#endif
# Goes to all four vectors
preamble:
    lui $k0, %hi(on_exception)
    addiu $k0, $k0, %lo(on_exception)
    jr $k0
    nop

.global install_vectors
install_vectors:
    mtc0 $zero, $18             # WatchLo
#ifdef LATE_VECTORS
    # libultra does this in between, and the cheat engine needs the time it takes
    lui $t0, 0xBFC0
    lw $t1, 0x7FC($t0)
    ori $t1, $t1, 8
    sw $t1, 0x7FC($t0)
#endif
    la $t1, preamble
.irp vector, 0x80000000, 0x80000080, 0x80000100, 0x80000180
    li $t0, \vector
    .irp offset, 0, 4, 8, 12
    lw $t2, \offset($t1)
    sw $t2, \offset($t0)
    .endr
.endr
    li $t0, 0x80000000
    li $t1, 0x80000190
1:
    cache 0x19, 0($t0)          # write back
    cache 0x10, 0($t0)          # and forget the old instructions
    addiu $t0, $t0, 16
    bne $t0, $t1, 1b
    nop
    jr $ra
    nop

.text
.macro each_register operation
    .set offset, 0
    .irp register, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25, 31
    \operation $\register, offset($k0)
    .set offset, offset + 8
    .endr
.endm

on_exception:
    la $k0, saved
    each_register sd
    mfhi $t0
    mflo $t1
    sd $t0, 144($k0)
    sd $t1, 152($k0)
    mfc0 $a0, $13               # Cause
    jal game_exception
    nop
    la $k0, saved
    ld $t0, 144($k0)
    ld $t1, 152($k0)
    mthi $t0
    mtlo $t1
    each_register ld
    eret

.bss
.balign 8
saved: .space 160
