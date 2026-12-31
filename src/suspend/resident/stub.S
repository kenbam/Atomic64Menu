# Runs on every exception of the game, in the memory behind the exception vectors. cheat_patcher in
# cheat_engine.S puts it there in place of cheat_stub, so the first 24 bytes have the same layout.
# May only change $k0 and $k1. Everything else is saved first.
# Reading the buttons from the buffer of the last controller transfer, borrowing memory only while the
# panel is open, and restoring PI_CART_ADDR last are ideas from John Steinmeyer's save states for the SC64.

#include "layout.h"
#include "registers.h"
#include "boot/ipl3_words.h"

#define CAUSE_EXC_MASK          0x007C
#define CAUSE_EXC_WATCH         (23 << 2)

#define MOVED_VECTOR            0x80000120
#define MOVE_VECTOR             (MOVED_VECTOR - 0x80000180)

#define MI_REGS                 0xA4300000
#define MI_INTR                 0x08
#define MI_INTR_SI              0x02
#define SI_REGS                 0xA4800000
#define SI_DRAM_ADDR            0x00
#define SI_STATUS               0x18
#define SI_STATUS_BUSY          0x0003
#define MI_MASK                 0x0C
#define MI_INTR_ALL             0x003F
#define MI_INTR_VI              0x08
#define SP_REGS                 0xA4040000
#define SP_STATUS               0x10
#define SP_STATUS_HALT          0x01
#define SP_STATUS_NOT_IDLE      0x0C            /* DMA busy, DMA full */
#define DPC_REGS                0xA4100000
#define DPC_END                 0x04
#define DPC_CURRENT             0x08
#define DPC_STATUS              0x0C
#define DPC_STATUS_XBUS         0x001           /* the commands are in DMEM */
#define DPC_STATUS_CMD_BUSY     0x040           /* working on a command */
#define DPC_STATUS_DMA_BUSY     0x100           /* reading commands */
#define DPC_STATUS_PIPE_BUSY    0x020           /* until the last picture is done */
#define RDP_SYNC_FULL           0xE9
#define RDP_SYNC_PIPE           0xE7

# A transfer has a command for each port: how many bytes to send and to receive, what it is, then room for the answer. 0 leaves a port
# out, and 0xFF means nothing. libultra puts one before each command, others put none. So the first byte that isn't 0xFF belongs to port 1.
# Reading the buttons has 1 byte to send, 4 to receive, and the command 1
#define READ_BUTTONS            0x0401          /* without the byte to send */
# Writing 32 bytes to a pak has 35 bytes to send, 1 to receive, and the command 3
#define PAK_WRITE               0x230103
# So many bytes can be before it, for ports that are left out
#define PAK_WRITE_BYTES         8
#define BUTTONS_Z_START_R       0x3010
# No controller has this one. libultra fills the answer with ones before it sends the command.
#define BUTTON_UNUSED           0x0040
#define HALF_SECOND             0x01650000      /* 23.4 of 46.9 million per second */

# About 100 ms in the cartridge, longer than a frame takes to draw
#define RCP_TRIES               0x2000
# Frames until it waits for them again to say that a game can't be suspended
#define RCP_PAUSE               60
# A transfer of 8 KB takes a few thousand
#define PI_TRIES                0x00100000

#define INDEX_WRITE_BACK_D      0x01
#define INDEX_INVALIDATE_I      0x00
#define ICACHE_SIZE             0x4000

# Lists for transfer, see entry.S
#define PANEL_OPEN              UNCACHED_ADDRESS(PANEL_CART_ADDRESS + PANEL_OPEN_OFFSET)
#define STATE_OPEN              UNCACHED_ADDRESS(STATE_CODE_CART_ADDRESS + PANEL_OPEN_OFFSET)

#define UNCACHED_PI             (UNCACHED_ADDRESS(PI_REGS_ADDRESS) >> 16)

# Offset of a variable from 0x80000000
#define PAGE(symbol)            %lo(symbol)

.set noat
.set noreorder

.section .stub, "awx", %progbits

.global stub
stub:
.global move_vector
move_vector:
    nop                         # replaced when the watch hits
    eret
    .word TRANSFER_ADDRESS + 4  # cheat_patcher copies the transfer code to 4 bytes before this
.global hold_start
hold_start:
    .word 0                     # Count when the buttons went down, 0 if they are up
.global saved_t0
saved_t0:
    .word 0, 0

stub_code:
    mfc0 $k0, C0_CAUSE
    andi $k1, $k0, CAUSE_EXC_MASK
    b check_cause
    xori $k1, $k1, CAUSE_EXC_WATCH

    ipl3_word 0x800001BC, stub, STUB_ADDRESS

check_cause:
    beqz $k1, watch
    andi $k1, $k0, CAUSE_EXC_MASK
    beqz $k1, interrupt
    andi $k1, $k0, CAUSE_PRE_NMI
to_game:
    j MOVED_VECTOR
    nop

    ipl3_word 0x800001D8, stub, STUB_ADDRESS

interrupt:
    bnezl $k1, 1f
    mtc0 $zero, C0_WATCH_LO     # the watch would survive a reset
1:
    # Go on after a controller transfer
    lui $k0, MI_REGS >> 16
    lw $k0, MI_INTR($k0)
arm_interrupt:
    andi $k0, $k0, MI_INTR_SI
    beqz $k0, to_game
    lui $k0, 0x8000
    b check_buttons
    sd $t0, PAGE(saved_t0)($k0)

    ipl3_word 0x80000200, stub, STUB_ADDRESS

check_buttons:
    sd $t1, PAGE(saved_t1)($k0)

    lui $t0, SI_REGS >> 16
arm_check:
    lw $t0, SI_DRAM_ADDR($t0)
    lui $t1, 0xA000
    or $t0, $t0, $t1
    # A console adds 0x38 to the address during the transfer. The block begins with 0xFF or 1.
    lb $t1, 0($t0)
    addiu $t1, $t1, 1
    andi $t1, $t1, 0xFFFD
    b find_command
    nop

    ipl3_word 0x8000022C, stub, STUB_ADDRESS
.global saved_dram_addr
saved_dram_addr:
    .word 0
    ipl3_word 0x80000234, stub, STUB_ADDRESS
    ipl3_word 0x80000238, stub, STUB_ADDRESS

find_command:
    bnezl $t1, 1f
    addiu $t0, $t0, -0x38
1:
    lb $t1, 0($t0)
    addiu $t1, $t1, 1
    bnez $t1, 2f
    andi $t1, $t0, 4            # not further than 5 bytes
    beqz $t1, 1b
    addiu $t0, $t0, 1
2:
    lwl $t1, 1($t0)
    lwr $t1, 4($t0)
    srl $k1, $t1, 16
    xori $k1, $k1, READ_BUTTONS
    bnez $k1, leave
    andi $k1, $t1, BUTTON_UNUSED
    bnez $k1, leave
    andi $t1, $t1, BUTTONS_Z_START_R
    b check_held
    xori $t1, $t1, BUTTONS_Z_START_R    # 0 if all are held

    ipl3_word 0x80000284, stub, STUB_ADDRESS
.global saved_cart_addr
saved_cart_addr:
    .word 0
    ipl3_word 0x8000028C, stub, STUB_ADDRESS

check_held:
    bnezl $t1, leave
    sw $zero, PAGE(hold_start)($k0)

    lw $k1, PAGE(hold_start)($k0)
.global hold_now
hold_now:                       # see PANEL_COUNT_OFFSET
    mfc0 $t0, C0_COUNT
    beqzl $k1, leave
    sw $t0, PAGE(hold_start)($k0)
.global hold_time
hold_time:
    subu $t0, $t0, $k1
    b check_time
.global hold_limit
hold_limit:
    lui $t1, HALF_SECOND >> 16

    ipl3_word 0x800002B8, stub, STUB_ADDRESS

check_time:
    sltu $t0, $t0, $t1
    bnez $t0, leave

    # The game must not miss that its last cartridge transfer ended. If one runs, the next controller transfer tries again.
arm_target:
    lui $t1, UNCACHED_PI
    lw $t0, PI_STATUS($t1)
    andi $t0, $t0, PI_STATUS_BUSY | PI_STATUS_INTR
    bnez $t0, leave
    lw $t0, PI_CART_ADDR($t1)   # running code in the cartridge changes it
    lui $t1, UNCACHED_ADDRESS(GUARD_CART_ADDRESS) >> 16
    jr $t1
    sw $t0, PAGE(saved_cart_addr)($k0)

    ipl3_word 0x800002E8, stub, STUB_ADDRESS

leave:
    ld $t0, PAGE(saved_t0)($k0)
    j MOVED_VECTOR
    ld $t1, PAGE(saved_t1)($k0)

    check_ipl3_words STUB_ADDRESS, STUB_ADDRESS + STUB_MAX_SIZE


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

    .word KEPT                  # ends what the guard compares
    .balign 8
.global saved_t1
saved_t1:
    .word 0, 0
.global saved_t2
saved_t2:
    .word 0, 0


.section .transfer, "awx", %progbits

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
    .word KEPT

.org transfer + TRANSFER_MODE_OFFSET
.global suspend_mode
suspend_mode:
    .word MODE_PANEL
.global suspend_tries
suspend_tries:
    .word 0                     # frames until it gives up
.global suspend_moments
suspend_moments:
    .word 0                     # frames to let go by, or clean moments if a game goes on


# Runs in the cartridge, where the game can't change it. No cartridge transfer may run meanwhile.
.section .guard, "awx", %progbits

# Goes to changed if the words from memory on are not those from copy on
.macro compare memory, copy, changed
    lui $t0, %hi(UNCACHED_ADDRESS(\copy))
    addiu $t0, $t0, %lo(UNCACHED_ADDRESS(\copy))
    lui $t1, %hi(\memory)
    addiu $t1, $t1, %lo(\memory)
1:
    lw $k1, 0($t0)
    addiu $k0, $k1, 1
    beqz $k0, 2f                # KEPT
    lw $k0, 0($t1)
    addiu $t0, $t0, 4
    beq $k0, $k1, 1b
    addiu $t1, $t1, 4
    b \changed
    lui $k0, 0x8000
2:
    lui $k0, 0x8000
.endm

.global guard
guard:
    b guard_start
    sw $zero, PAGE(hold_start)($k0)
.org guard + GUARD_ARM_OFFSET
    # While a state is wanted, go from every interrupt of the picture or the controllers straight to arm_target. See GUARD_ARM_OFFSET.
    .word arm_check, 0x10000000 | (((arm_target - arm_check) / 4 - 1) & 0xFFFF)
    lw $t0, SI_DRAM_ADDR($t0)
    .word arm_interrupt
    andi $k0, $k0, MI_INTR_VI | MI_INTR_SI
    andi $k0, $k0, MI_INTR_SI
guard_start:
    compare resume, (WATCH_COPY_ADDRESS + (resume - watch)), stay
    lui $t1, UNCACHED_PI
    lw $t0, PI_DRAM_ADDR($t1)
    sw $t0, PAGE(saved_dram_addr)($k0)
    sd $t2, PAGE(saved_t2)($k0)
    compare transfer, TRANSFER_COPY_ADDRESS, stay_and_resume

    lw $t2, PAGE(suspend_mode)($k0)
    beqz $t2, wait_rcp
    li $k1, RCP_TRIES
    # The comparison ends before these words. With any other value they belong to the game.
    lui $t1, MODE_CONTINUE >> 16
    ori $t1, $t1, MODE_CONTINUE & 0xFFFF
    beq $t1, $t2, 1f
    lui $t1, MODE_SUSPEND >> 16
    ori $t1, $t1, MODE_SUSPEND & 0xFFFF
    # A state can only be taken at the start of a picture, when nothing else is going on. The rules are from
    # SC64 Save States by John Steinmeyer (mt_why in monitor.S and state_service in hook.c).
    bne $t1, $t2, stay_and_resume
1:
    lui $t0, %hi(STATE_OPEN)
    lw $t1, PAGE(suspend_tries)($k0)
    beqz $t1, wait_rcp          # no clean moment, only a message
    addiu $t1, $t1, -1

    lui $k1, MI_REGS >> 16
    lw $k0, MI_INTR($k1)
    lw $k1, MI_MASK($k1)
    and $k1, $k0, $k1           # a game may leave others pending that it doesn't use
    andi $k0, $k1, MI_INTR_SI
    bnez $k0, transfer_ended
    andi $k0, $k1, MI_INTR_VI
    beqz $k0, stay_and_resume
    lui $k0, 0x8000
    sw $t1, PAGE(suspend_tries)($k0)

    # Half of a save on a Controller Pak would stay there until the game goes on
    lui $t1, MODE_SUSPEND >> 16
    ori $t1, $t1, MODE_SUSPEND & 0xFFFF
    bne $t1, $t2, 1f
    lw $t1, PAGE(suspend_moments)($k0)
    beqz $t1, 1f
    addiu $t1, $t1, -1
    b stay_and_resume
    sw $t1, PAGE(suspend_moments)($k0)
1:
    move $t1, $k1
    andi $t1, $t1, MI_INTR_ALL
    xori $t1, $t1, MI_INTR_VI
    bnez $t1, stay_and_resume

    mfc0 $t1, C0_CAUSE
    mfc0 $k1, C0_STATUS
    and $t1, $t1, $k1
    andi $t1, $t1, 0xFF00
    xori $t1, $t1, CAUSE_RCP
    bnez $t1, stay_and_resume

    lui $k1, SP_REGS >> 16
    lw $t1, SP_STATUS($k1)
    andi $t1, $t1, SP_STATUS_HALT | SP_STATUS_NOT_IDLE
    xori $t1, $t1, SP_STATUS_HALT
    bnez $t1, stay_and_resume
    lui $k1, DPC_REGS >> 16
    lw $t1, DPC_STATUS($k1)
    andi $t2, $t1, DPC_STATUS_DMA_BUSY | DPC_STATUS_PIPE_BUSY
    bnez $t2, stay_and_resume
    andi $t2, $t1, DPC_STATUS_CMD_BUSY
    # A command after the full sync leaves this set until the next list. 1080 ends each picture with a full sync and a pipe sync.
    beqz $t2, 1f
    lw $t2, DPC_END($k1)
    lw $k1, DPC_CURRENT($k1)
    bne $k1, $t2, stay_and_resume
    srl $k1, $t2, 4
    beqz $k1, stay_and_resume
    andi $t1, $t1, DPC_STATUS_XBUS
    sll $t1, $t1, 26            # DMEM is at 0x04000000
    lui $k1, 0xA000
    or $k1, $k1, $t1
    addu $t2, $t2, $k1
    lw $t1, -16($t2)
    lw $t2, -8($t2)
    srl $t1, $t1, 24
    xori $t1, $t1, RDP_SYNC_FULL
    bnez $t1, stay_and_resume
    srl $t2, $t2, 24
    xori $t2, $t2, RDP_SYNC_PIPE
    bnez $t2, stay_and_resume
1:

    # The last command of the PIF has to be one that rcp_load can send again
    lui $k1, SI_REGS >> 16
    lw $t1, SI_STATUS($k1)
    andi $t1, $t1, SI_STATUS_BUSY
    bnez $t1, stay_and_resume
    lw $t2, SI_DRAM_ADDR($k1)
    lui $t1, 0xA000
    or $t2, $t2, $t1
    lb $t1, 0($t2)              # as in the exception handler above
    addiu $t1, $t1, 1
    andi $t1, $t1, 0xFFFD
    bnezl $t1, 1f
    addiu $t2, $t2, -0x38
1:
    lb $t1, 0($t2)
    addiu $t1, $t1, 1
    bnez $t1, 2f
    andi $t1, $t2, 4
    beqz $t1, 1b
    addiu $t2, $t2, 1
2:
    lb $t1, 0($t2)
    xori $t1, $t1, 1            # bytes to send
    bnez $t1, stay_and_resume
    lb $t1, 2($t2)
    andi $t1, $t1, 0xFE         # 0 asks what is connected, 1 reads the buttons
    bnez $t1, stay_and_resume
    nop
    lw $t1, PAGE(suspend_moments)($k0)
    beqz $t1, open
    addiu $t0, $t0, %lo(STATE_OPEN)
    addiu $t1, $t1, -1
    b stay_and_resume
    sw $t1, PAGE(suspend_moments)($k0)

# After a write to the memory of a Controller Pak in any port, the frames are counted from the start again
transfer_ended:
    lui $k1, SI_REGS >> 16
    lw $t2, SI_DRAM_ADDR($k1)
    lui $t1, 0xA000
    or $t2, $t2, $t1
    lui $k1, PAK_WRITE >> 16
    ori $k1, $k1, PAK_WRITE & 0xFFFF
    li $k0, PAK_WRITE_BYTES
1:
.irp added, 0, 0x38             # a console adds this
    lwl $t1, 0 - \added($t2)
    lwr $t1, 3 - \added($t2)
    srl $t1, $t1, 8
    beq $t1, $k1, 2f
    lb $t0, 3 - \added($t2)
.endr
    addiu $k0, $k0, -1
    bnez $k0, 1b
    addiu $t2, $t2, 1
    b stay_and_resume
    nop
2:
    andi $t0, $t0, 0x80
    bnez $t0, stay_and_resume   # from 0x8000 on there is no memory. A Rumble Pak is switched there.
    lui $k0, 0x8000
    lw $t0, PAGE(suspend_moments)($k0)
    li $t1, PAK_QUIET_FRAMES
    sltu $t0, $t0, $t1
    beqz $t0, stay_and_resume   # more are left, because a game has just started
    nop
    b stay_and_resume
    sw $t1, PAGE(suspend_moments)($k0)

# Nothing else may use the memory that the panel borrows
wait_rcp:
    lui $t0, SP_REGS >> 16
    lw $t0, SP_STATUS($t0)
    lui $t1, DPC_REGS >> 16
    lw $t1, DPC_STATUS($t1)
    andi $t0, $t0, SP_STATUS_HALT
    beqz $t0, 1f
    andi $t0, $t1, DPC_STATUS_DMA_BUSY
    bnez $t0, 1f
    andi $t1, $t1, DPC_STATUS_CMD_BUSY | DPC_STATUS_PIPE_BUSY
    xori $t1, $t1, DPC_STATUS_CMD_BUSY | DPC_STATUS_PIPE_BUSY
    beqz $t1, 1f                # only one of them is a command left over, or a list that isn't finished
    lui $t0, %hi(PANEL_OPEN)
    beqz $t2, open
    addiu $t0, $t0, %lo(PANEL_OPEN)
    addiu $t0, $t0, STATE_OPEN - PANEL_OPEN
    li $t1, NO_TRIES_LEFT
    b open
    sw $t1, PAGE(suspend_tries)($k0)
1:
    bnez $k1, wait_rcp
    addiu $k1, $k1, -1
    bnez $t2, 2f
    li $t1, RCP_PAUSE
    # The next controller transfer tries again, not only in half a second
    mfc0 $t0, C0_COUNT
    lui $t1, HALF_SECOND >> 16
    subu $t0, $t0, $t1
    b stay_and_resume
    sw $t0, PAGE(hold_start)($k0)
2:
    b stay_and_resume
    sw $t1, PAGE(suspend_tries)($k0)

open:
    lui $t1, %hi(transfer)
    addiu $t1, $t1, %lo(transfer)
    jr $t1
    nop

stay:
    lui $t1, %hi(leave)
    addiu $t1, $t1, %lo(leave)
    jr $t1
    nop
stay_and_resume:
    lui $t1, %hi(resume)
    addiu $t1, $t1, %lo(resume)
    jr $t1
    nop
