# Runs on every exception of the game, in the memory behind the exception vectors. cheat_patcher in
# cheat_engine.S puts it there in place of cheat_stub, so the first 36 bytes have the same layout.
# May only change $k0 and $k1. Everything else is saved first.
# Reading the buttons from the buffer of the last controller transfer, borrowing memory only while the
# panel is open, and restoring PI_CART_ADDR last are ideas from John Steinmeyer's save states for the SC64.

#include "layout.h"
#include "registers.h"

#define CAUSE_EXC_MASK          0x007C
#define CAUSE_EXC_WATCH         (23 << 2)

#define MOVED_VECTOR            0x80000120
#define MOVE_VECTOR             (MOVED_VECTOR - 0x80000180)

#define MI_REGS                 0xA4300000
#define MI_INTR                 0x08
#define MI_INTR_SI              0x02
#define SI_REGS                 0xA4800000
#define SI_DRAM_ADDR            0x00
#define SP_REGS                 0xA4040000
#define SP_STATUS               0x10
#define SP_STATUS_HALT          0x01
#define DPC_REGS                0xA4100000
#define DPC_STATUS              0x0C
#define DPC_STATUS_BUSY         0x140           /* reading commands */

# Joybus command to read a controller, with 1 byte to send and 4 to receive
#define READ_BUTTONS            0xFF010401
#define BUTTONS_Z_START_R       0x3010
# No controller has this one. libultra fills the answer with ones before it sends the command.
#define BUTTON_UNUSED           0x0040
#define HALF_SECOND             0x01650000      /* 23.4 of 46.9 million per second */

# About 100 ms, longer than a frame takes to draw
#define RCP_TRIES               0x00020000
# A transfer of 8 KB takes a few thousand
#define PI_TRIES                0x00100000

#define INDEX_WRITE_BACK_D      0x01
#define INDEX_INVALIDATE_I      0x00
#define ICACHE_SIZE             0x4000

#define UNCACHED_PI             (UNCACHED_ADDRESS(PI_REGS_ADDRESS) >> 16)

# Offset of a variable from 0x80000000
#define PAGE(symbol)            %lo(symbol)

.set noat
.set noreorder

# The IPL3 leaves a copy of itself here. Some games check a word of it, and stop or break something if it changed.
.macro ipl3_word address, value
    .org stub + (\address - STUB_ADDRESS)
    .word \value
.endm

.section .stub, "awx", %progbits

.global stub
stub:
move_vector:
    nop                         # replaced when the watch hits
    eret
    .word TRANSFER_ADDRESS      # tells cheat_patcher where the transfer code goes
hold_start:
    .word 0                     # Count when the buttons went down, 0 if they are up
saved_t0:
    .word 0, 0
saved_t1:
    .word 0, 0
saved_cart_addr:
    .word 0

stub_code:
    mfc0 $k0, C0_CAUSE
    andi $k1, $k0, CAUSE_EXC_MASK
    beqz $k1, interrupt
    xori $k1, $k1, CAUSE_EXC_WATCH
    beqz $k1, watch
    nop
to_game:
    j MOVED_VECTOR
    nop
saved_dram_addr:
    .word 0

    # Banjo-Kazooie
    ipl3_word 0x800001D8, 0xAC2B0010

check_buttons:
    sd $t1, PAGE(saved_t1)($k0)

    # A console adds 0x38 to the address during the transfer. The buffer has whole cache lines.
    lui $t0, SI_REGS >> 16
    lw $t0, SI_DRAM_ADDR($t0)
    andi $t1, $t0, 0x8
    bnezl $t1, 1f
    addiu $t0, $t0, -0x38
1:
    lui $t1, 0xA000
    b read_buttons
    or $t0, $t0, $t1

    # Banjo-Kazooie, Diddy Kong Racing, Kirby 64, 1080 Snowboarding
    ipl3_word 0x80000200, 0xAC290000

interrupt:
    # The watch would survive a reset
    andi $k1, $k0, CAUSE_PRE_NMI
    bnezl $k1, 1f
    mtc0 $zero, C0_WATCH_LO
1:
    # Go on after a controller transfer
    lui $k0, MI_REGS >> 16
    lw $k0, MI_INTR($k0)
    andi $k0, $k0, MI_INTR_SI
    beqz $k0, to_game
    lui $k0, 0x8000
    b check_buttons
    sd $t0, PAGE(saved_t0)($k0)

    # Banjo-Kazooie
    ipl3_word 0x8000022C, 0x12600004

saved_t2:
    .word 0, 0

    # Banjo-Kazooie
    ipl3_word 0x80000238, 0x10000003

read_buttons:
    lw $t1, 0($t0)
    li $k1, READ_BUTTONS
    bne $t1, $k1, leave
    lhu $t1, 4($t0)
    andi $k1, $t1, BUTTON_UNUSED
    bnez $k1, leave
    andi $t1, $t1, BUTTONS_Z_START_R
    xori $t1, $t1, BUTTONS_Z_START_R
    bnezl $t1, leave
    sw $zero, PAGE(hold_start)($k0)

    lw $k1, PAGE(hold_start)($k0)
    mfc0 $t0, C0_COUNT
    beqzl $k1, leave
    sw $t0, PAGE(hold_start)($k0)
    subu $t0, $t0, $k1
    b 1f
    lui $t1, HALF_SECOND >> 16

    # Diddy Kong Racing
    ipl3_word 0x80000284, 0x240B17D7

1:
    sltu $t0, $t0, $t1
    bnez $t0, leave

    # Nothing else may use the memory the panel borrows, and the game must not miss that its last
    # cartridge transfer ended. If this takes too long, the next controller transfer tries again.
    lui $k1, RCP_TRIES >> 16
wait_rcp:
    lui $t0, SP_REGS >> 16
    lw $t0, SP_STATUS($t0)
    lui $t1, DPC_REGS >> 16
    lw $t1, DPC_STATUS($t1)
    andi $t0, $t0, SP_STATUS_HALT
    beqz $t0, try_again
    andi $t1, $t1, DPC_STATUS_BUSY
    b 1f
    lui $t0, UNCACHED_PI

    # Yoshi's Story
    ipl3_word 0x800002B8, 0x8941680C

1:
    lw $t0, PI_STATUS($t0)
    andi $t0, $t0, PI_STATUS_BUSY | PI_STATUS_INTR
    or $t0, $t0, $t1
    beqz $t0, open_panel
    nop
try_again:
    bnez $k1, wait_rcp
    addiu $k1, $k1, -1

leave:
    ld $t0, PAGE(saved_t0)($k0)
    j MOVED_VECTOR
    ld $t1, PAGE(saved_t1)($k0)

    # Perfect Dark, Mickey's Speedway
    ipl3_word 0x800002E8, 0xC86E2000


# The game writes the vector. Run "addiu base, base, MOVE_VECTOR" for the base register of its
# store instruction, as in cheat_engine.S.
.section .watch, "awx", %progbits
.global watch
watch:
    mfc0 $k0, C0_EPC
    lw $k0, 0($k0)
    lui $k1, 0x03E0
    and $k0, $k0, $k1
    srl $k1, $k0, 5
    or $k0, $k0, $k1
    li $k1, 0x24000000 | (MOVE_VECTOR & 0xFFFF)
    or $k0, $k0, $k1
    lui $k1, 0xA000
    sw $k0, PAGE(move_vector)($k1)
    addiu $k1, $k1, PAGE(move_vector)
    jr $k1                      # uncached, the old instruction may be in the cache
    nop

# The memory of the game is back. PI_CART_ADDR has to be last, reading the cartridge changes it.
.global resume
resume:
    lui $k0, 0x8000
    lui $t1, UNCACHED_PI
    lw $t0, PAGE(saved_dram_addr)($k0)
    sw $t0, PI_DRAM_ADDR($t1)
    lw $t0, PAGE(saved_cart_addr)($k0)
    sw $t0, PI_CART_ADDR($t1)
    b leave
    ld $t2, PAGE(saved_t2)($k0)


.section .transfer, "awx", %progbits

open_panel:
    sw $zero, PAGE(hold_start)($k0)
    lui $t1, UNCACHED_PI
    sd $t2, PAGE(saved_t2)($k0)
    lw $t0, PI_DRAM_ADDR($t1)
    sw $t0, PAGE(saved_dram_addr)($k0)
    lw $t0, PI_CART_ADDR($t1)
    sw $t0, PAGE(saved_cart_addr)($k0)
    lui $t0, %hi(open_transfers_cart)
    addiu $t0, $t0, %lo(open_transfers_cart)

# $t0 is a list of transfers in the cartridge. Each has two registers and what to write to them. The
# last one has a 0 and the address to continue at.
.global transfer
transfer:
    lui $t1, 0x8000
1:
    cache INDEX_WRITE_BACK_D, 0($t1)
    cache INDEX_INVALIDATE_I, 0($t1)
    addiu $t1, $t1, 0x10
    andi $t2, $t1, ICACHE_SIZE
    beqz $t2, 1b
next_transfer:
    lui $k0, UNCACHED_PI
    lui $k1, PI_TRIES >> 16
1:
    lw $t1, PI_STATUS($k0)
    andi $t1, $t1, PI_STATUS_BUSY
    beqz $t1, 2f
    addiu $k1, $k1, -1
    bnez $k1, 1b
    nop
2:
    lw $t1, 0($t0)
    lw $t2, 4($t0)
    lw $k0, 8($t0)
    lw $k1, 12($t0)
    beqz $t1, 3f
    addiu $t0, $t0, 16
    sw $t2, 0($t1)
    b next_transfer
    sw $k1, 0($k0)
3:
    jr $t2
    nop
