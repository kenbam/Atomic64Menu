# Start and end of the panel. $t0 to $t2 are already saved by stub.S.

#include "layout.h"
#include "registers.h"

#define STACK_SIZE              0x700
#define FRAME_SIZE              0x110
#define SAVED(index)            (0x10 + (index) * 8)

# Address of something in the panel, before it is copied to the memory of the console
#define IN_CARTRIDGE(symbol)    (symbol - PANEL_ADDRESS + UNCACHED_ADDRESS(PANEL_CART_ADDRESS))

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
    .word 0
1:
    addiu $k0, $k0, %lo(stack_end - FRAME_SIZE)
.irp register, 1, 2, 3, 4, 5, 6, 7, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 28, 29, 30, 31
    sd $\register, SAVED(\register)($k0)
.endr
    mflo $t0
    mfhi $t1
    sd $t0, SAVED(8)($k0)
    sd $t1, SAVED(9)($k0)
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
    lui $t0, %hi(IN_CARTRIDGE(close_transfers))
    j transfer
    addiu $t0, $t0, %lo(IN_CARTRIDGE(close_transfers))


.section .panel_transfers, "a", %progbits

# Lists for transfer in stub.S
.global open_transfers
open_transfers:
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, KEY, SC64_KEY_RESET
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, KEY, SC64_KEY_UNLOCK_1
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, KEY, SC64_KEY_UNLOCK_2
    .word PI(PI_CART_ADDR), SC64_BUFFER_ADDRESS, PI(PI_RD_LEN), PANEL_SIZE - 1
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, PI(PI_STATUS), PI_STATUS_CLEAR_INTR
    .word PI(PI_CART_ADDR), PANEL_CART_ADDRESS, PI(PI_WR_LEN), PANEL_SIZE - 1
    .word 0, panel_start, 0, 0

close_transfers:
    .word PI(PI_DRAM_ADDR), PANEL_MEMORY, PI(PI_STATUS), PI_STATUS_CLEAR_INTR
    .word PI(PI_CART_ADDR), SC64_BUFFER_ADDRESS, PI(PI_WR_LEN), PANEL_SIZE - 1
    .word PI(PI_STATUS), PI_STATUS_CLEAR_INTR, KEY, SC64_KEY_LOCK
    .word 0, resume, 0, 0

.section .panel_stack, "aw", %nobits
    .balign 16
    .space STACK_SIZE
stack_end:
