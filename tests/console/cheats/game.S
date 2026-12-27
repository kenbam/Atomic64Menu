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

# void swap_registers (const uint64_t *loaded, uint64_t *seen): fills the registers, clears the first word of the
# cheats, lets an exception come, and stores the registers. HI and LO are the last two.
.macro all_registers operation
    .set offset, 0
    .irp register, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 28, 30, 31
    \operation $\register, offset($k0)
    .set offset, offset + 8
    .endr
.endm

.global swap_registers
swap_registers:
    mtc0 $zero, $12             # no interrupts, so $k0 and $k1 can be used
    nop
    nop
    nop
    move $k0, $a1
    la $k1, seen_address
    sw $a1, 0($k1)
    la $k1, kept
    .irp register, 16, 17, 18, 19, 20, 21, 22, 23, 28, 30, 31
    sd $\register, 0($k1)
    addiu $k1, $k1, 8
    .endr
    la $k0, 0x807C5C00
    sw $zero, 0($k0)
    li $k0, 0x100
    mtc0 $k0, $13               # an interrupt by software, waits until they are on
    move $k0, $a0
    ld $t0, 224($k0)
    ld $t1, 232($k0)
    mthi $t0
    mtlo $t1
    all_registers ld
    li $k0, 0x20000101
    mtc0 $k0, $12
    nop
    nop
    nop
    nop
    mtc0 $zero, $12
    nop
    nop
    nop
    lui $k0, %hi(seen_address)
    lw $k0, %lo(seen_address)($k0)
    all_registers sd
    mfhi $t0
    mflo $t1
    sd $t0, 224($k0)
    sd $t1, 232($k0)
    la $k1, kept
    .irp register, 16, 17, 18, 19, 20, 21, 22, 23, 28, 30, 31
    ld $\register, 0($k1)
    addiu $k1, $k1, 8
    .endr
    li $k0, 0x20000401
    mtc0 $k0, $12
    jr $ra
    nop

.bss
.balign 8
saved: .space 160
kept: .space 88
seen_address: .space 4
