# The exception handler of the panel comes here after each controller transfer, instead of going to check_buttons in stub.S.
# $t0 is already saved, $k0 is 0x80000000. Everything else belongs to the game.

#define SAVED(index)            ((index) * 8)

.set noat
.set noreorder

.section .text.auto_entry, "ax", %progbits

.global auto_entry
auto_entry:
    lui $k1, %hi(saved)
    addiu $k1, $k1, %lo(saved)
.irp register, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 24, 25, 28, 29, 30, 31
    sd $\register, SAVED(\register)($k1)
.endr
    mflo $t0
    mfhi $t1
    sd $t0, SAVED(16)($k1)
    sd $t1, SAVED(17)($k1)
    lui $sp, %hi(stack_end - 32)
    jal auto_next
    addiu $sp, $sp, %lo(stack_end - 32)

    lui $k1, %hi(saved)
    addiu $k1, $k1, %lo(saved)
    move $k0, $v0               # where to go on
    ld $t0, SAVED(16)($k1)
    ld $t1, SAVED(17)($k1)
    mtlo $t0
    mthi $t1
.irp register, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 24, 25, 28, 29, 30, 31
    ld $\register, SAVED(\register)($k1)
.endr
    move $k1, $k0
    jr $k1
    lui $k0, 0x8000

# The stack of the panel is too small for these. The sums stay there, or they would add up their own stack.
.irp function, panel_buttons, note, picture, opened
.global \function\()_own_stack
\function\()_own_stack:
    lui $t0, %hi(saved)
    addiu $t0, $t0, %lo(saved)
    sd $sp, SAVED(26)($t0)
    sd $ra, SAVED(27)($t0)
    lui $sp, %hi(stack_end - 32)
    jal \function
    addiu $sp, $sp, %lo(stack_end - 32)
    lui $t0, %hi(saved)
    addiu $t0, $t0, %lo(saved)
    ld $ra, SAVED(27)($t0)
    jr $ra
    ld $sp, SAVED(26)($t0)
.endr

.section .bss.auto_entry, "aw", %nobits
    .balign 16
saved:
    .space SAVED(32)
    .space 0x400
    .balign 16
stack_end:
