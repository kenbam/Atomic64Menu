# Start and end of the panel, and of state.c, which is in the same memory at other times. $t0 to $t2 are already saved by stub.S.

#include "layout.h"
#include "registers.h"

/* Half a second. Emulators read the buttons once per frame. */
#define HOLD_READS              30
#define FRAME_SIZE              0x110
#define SAVED(index)            (0x10 + (index) * 8)

#define PI(register)            UNCACHED_ADDRESS(PI_REGS_ADDRESS + register)
#define KEY                     UNCACHED_ADDRESS(SC64_REGS_ADDRESS + SC64_REG_KEY)
#define PANEL_MEMORY            (PANEL_ADDRESS & 0x1FFFFFFF)

.set noat
.set noreorder

.section .panel_start, "awx", %progbits

.global panel_start
panel_start:
    b 1f
    lui $k0, %hi(stack_end - FRAME_SIZE)
.org panel_start + PANEL_CONFIG_OFFSET
.global config
config:
    .space 24

# Lists for transfer in stub.S. They are read from the cartridge.
.org panel_start + PANEL_OPEN_OFFSET
open_transfers:
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, KEY, SC64_KEY_RESET
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, KEY, SC64_KEY_UNLOCK_1
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, KEY, SC64_KEY_UNLOCK_2
    .word PI(PI_CART_ADDR), SC64_BUFFER_ADDRESS, PI(PI_RD_LEN), PANEL_SIZE - 1
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, PI(PI_STATUS), PI_STATUS_CLEAR_INTR
    .word PI(PI_CART_ADDR), overlay_cart_address, PI(PI_WR_LEN), PANEL_SIZE - 1
    .word 0, panel_start, 0, 0

close_transfers:
.set CLOSE_OFFSET, close_transfers - panel_start
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, PI(PI_STATUS), PI_STATUS_CLEAR_INTR
    .word PI(PI_CART_ADDR), SC64_BUFFER_ADDRESS, PI(PI_WR_LEN), PANEL_SIZE - 1
    .word PI(PI_STATUS), PI_STATUS_CLEAR_INTR, KEY, SC64_KEY_LOCK
    .word 0, resume, 0, 0

.org panel_start + PANEL_COUNT_OFFSET
    .word hold_now
    addiu $t0, $k1, 1
    .word hold_time
    sw $t0, %lo(hold_start)($k0)
    .word hold_limit
    li $t1, HOLD_READS
1:
    addiu $k0, $k0, %lo(stack_end - FRAME_SIZE)
.irp register, 1, 2, 3, 4, 5, 6, 7, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 28, 29, 30, 31
    sd $\register, SAVED(\register)($k0)
.endr
    mflo $t0
    mfhi $t1
    sd $t0, SAVED(8)($k0)
    sd $t1, SAVED(9)($k0)
    addiu $a0, $k0, SAVED(0)
    lui $gp, %hi(_gp)
    addiu $gp, $gp, %lo(_gp)
    jal panel_main
    move $sp, $k0

    move $k0, $sp
    ld $t0, SAVED(8)($k0)
    ld $t1, SAVED(9)($k0)
    mtlo $t0
    mthi $t1
.irp register, 1, 2, 3, 4, 5, 6, 7, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 28, 30, 31, 29
    ld $\register, SAVED(\register)($k0)
.endr
    lui $t0, %hi(overlay_cart_uncached + CLOSE_OFFSET)
    j transfer
    addiu $t0, $t0, %lo(overlay_cart_uncached + CLOSE_OFFSET)


.global stack_end, stack_frame
.equ stack_end, PANEL_ADDRESS + PANEL_SIZE
.equ stack_frame, FRAME_SIZE
