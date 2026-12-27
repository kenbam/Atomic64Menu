#include "cheat_engine.h"


#define C0_COUNT                $9
#define C0_COMPARE              $11
#define C0_STATUS               $12
#define C0_CAUSE                $13
#define C0_EPC                  $14
#define C0_WATCH_LO             $18
#define C0_WATCH_HI             $19

#define STATUS_IE_IM7           0x8001
#define CAUSE_IP_PRE_NMI        0x1000
#define CAUSE_EXC_MASK          0x007C
#define CAUSE_EXC_WATCH         (23 << 2)

#define WATCH_VECTOR            ((CHEAT_VECTOR & 0x1FFFFFF8) | 1)
#define WATCH_TIMER_PERIOD      512

#define HIT_INVALIDATE_I        0x10
#define HIT_WRITE_BACK_D        0x19

#define OS_MEM_SIZE             0x318
#define OS_MEM_SIZE_X105        0x3F0

#define MTC0_WATCH_LO           0x40809000
#define MTC0_WATCH_LO_MASK      0xFFE0FFFF

# Offsets from 0x80000000 or 0xA0000000
#define VECTOR                  (CHEAT_VECTOR & 0xFFFF)
#define ADJUST                  (CHEAT_STUB & 0xFFFF)
#define ENGINE_ADDRESS          (ADJUST + 8)
#define ENGINE_LAST             (ADJUST + 12)
#define SPARE_SIZE              (ADJUST + 16)
#define SPARE_SUM               (ADJUST + 20)
#define SAVED                   0x168       // the end of cheat_early, which is not used any more by then
#define STUB_CODE               (CHEAT_STUB + 24)
#define EARLY_JUMP              0x15C
#define KEPT                    0xFFFFFFFF
#define JUMP(address)           (0x08000000 | (((address) & 0x0FFFFFFF) >> 2))

# The IPL3 leaves a copy of itself behind the vectors. Some games check a word of it. When it changed
# they stop or break something. The code is placed around these words, and copy_code skips them.
.macro ipl3_word address, start, start_address
    .org \start + (\address - \start_address), 0xFF     # what fills a gap is KEPT as well
    .word KEPT
.endm

.macro sync_line offset, base
    cache HIT_WRITE_BACK_D, \offset(\base)
    cache HIT_INVALIDATE_I, \offset(\base)
.endm


.set noat
.set noreorder
.section .text.cheat_engine, "ax", %progbits


# Runs in place of the jump from IPL3 to the game. $t1 is the address of the game,
# which is also where IPL3 loaded the first MiB to.
.global cheat_patcher
cheat_patcher:
    move $s8, $ra
    lui $t3, CHEAT_PATCHER_ADDRESS >> 16
    ori $t3, $t3, cheat_patcher_end - cheat_patcher

    # IPL3 only stores the memory size when it initializes the RDRAM, which is skipped with cheats
    lw $t4, 0($t3)
    lui $t5, 0xA000
    sw $t4, OS_MEM_SIZE($t5)
    sw $t4, OS_MEM_SIZE_X105($t5)

    addiu $t4, $t3, 12
boot_writes:
    lw $t5, 0($t4)
    beqz $t5, boot_writes_done
    lw $t6, 4($t4)
    sb $t6, 0($t5)
    srl $t5, $t5, 2             # cache with an odd address is an error on the console, not in emulators
    sll $t5, $t5, 2
    sync_line 0, $t5
    b boot_writes
    addiu $t4, $t4, 8
boot_writes_done:

    # The spare copy is for games that clear the whole memory when they start
    lui $t4, CHEAT_ENGINE_SOURCE >> 16
    lw $t5, 8($t3)
    beqz $t5, spare_done
    lui $t6, CHEAT_SPARE >> 16
copy_spare:
    lw $t7, 0($t4)
    sw $t7, (CHEAT_SPARE & 0xFFFF)($t6)
    addiu $t4, $t4, 4
    addiu $t5, $t5, -4
    bnez $t5, copy_spare
    addiu $t6, $t6, 4
spare_done:

    lui $t4, CHEAT_ENGINE_SOURCE >> 16
    lw $t5, 4($t3)
    lui $t6, CHEAT_PATCHER_ADDRESS >> 16
    ori $t6, $t6, cheat_stub_params - cheat_patcher
    lw $t6, 0($t6)
    bal copy_code
    addiu $t6, $t6, -4
    lui $t4, CHEAT_PATCHER_ADDRESS >> 16
    ori $t4, $t4, cheat_stub - cheat_patcher
    li $t5, cheat_stub_end - cheat_stub
    li $t6, CHEAT_STUB
    bal copy_code
    nop
    lui $t4, CHEAT_PATCHER_ADDRESS >> 16
    ori $t4, $t4, cheat_early - cheat_patcher
    li $t5, cheat_early_end - cheat_early
    li $t6, CHEAT_EARLY
    bal copy_code
    nop

    # Later libultra versions clear WatchLo right before they write the exception vectors.
    # Remove that, the enabler codes made for the GameShark do the same.
    # Also look for the code osInitialize copies to the vectors:
    #   lui $k0, HI / addiu $k0, $k0, LO / jr $k0 / nop
    # The debugger library has the same behind an mtc0 to ErrorEPC, that one does not count.
    move $t4, $t1
    lui $t5, 0x0010
    addu $t5, $t5, $t4
    li $t6, MTC0_WATCH_LO
    li $t7, MTC0_WATCH_LO_MASK
    li $t8, 0x3C1A
    move $t9, $zero             # set when the exception code was found
scan:
    lw $k0, 0($t4)
    and $k1, $k0, $t7
    bne $k1, $t6, 1f
    srl $k0, $k0, 16
    sw $zero, 0($t4)
    sync_line 0, $t4
1:
    bne $k0, $t8, scan_next
    lhu $k0, 4($t4)
    xori $k0, $k0, 0x275A
    lw $k1, 8($t4)
    bnez $k0, scan_next
    lui $k0, 0x0340
    ori $k0, $k0, 0x0008
    bne $k0, $k1, scan_next
    lw $k1, -4($t4)
    lui $k0, 0x409A
    ori $k0, $k0, 0xF000
    bnel $k0, $k1, scan_next
    li $t9, 1
scan_next:
    addiu $t4, $t4, 4
    bne $t4, $t5, scan
    nop

    # The jump to the stub goes to the vector, and the watch catches the game replacing it
    li $k0, CHEAT_VECTOR
    li $t5, JUMP(STUB_CODE)
    bnez $t9, 1f
    nop
    li $t5, JUMP(CHEAT_EARLY)
1:
    sw $t5, 0($k0)
    sw $zero, 4($k0)
    sync_line 0, $k0
    li $k0, WATCH_VECTOR
    mtc0 $k0, C0_WATCH_LO
    mtc0 $zero, C0_WATCH_HI
    bnez $t9, start_game
    nop

    # The code that writes the vectors is loaded later, and may clear WatchLo first
    mfc0 $k0, C0_COUNT
    addiu $k0, $k0, WATCH_TIMER_PERIOD
    mtc0 $k0, C0_COMPARE
    mfc0 $k0, C0_STATUS
    ori $k0, $k0, STATUS_IE_IM7
    mtc0 $k0, C0_STATUS

start_game:
    move $ra, $s8
    jr $t1
    move $s8, $zero

# Copies $t5 bytes from $t4 to $t6, without the words that stay as they are
copy_code:
    lw $t7, 0($t4)
    addiu $t8, $t7, 1
    bnezl $t8, 1f
    sw $t7, 0($t6)
1:
    sync_line 0, $t6
    addiu $t4, $t4, 4
    addiu $t5, $t5, -4
    bnez $t5, copy_code
    addiu $t6, $t6, 4
    jr $ra
    nop


# Handles every exception while the game runs. Lives right behind the vectors, in memory games leave alone.
# The cheats are elsewhere, since there is little space here. May only change $k0 and $k1.
cheat_stub:
    nop                         # ADJUST, replaced when the watch hits
    eret
.global cheat_stub_params
cheat_stub_params:              # cheat_stub_params_t
    .word 0, 0, 0, 0
.org cheat_stub + (STUB_CODE - CHEAT_STUB)
    mfc0 $k0, C0_CAUSE
    andi $k1, $k0, CAUSE_IP_PRE_NMI
    andi $k0, $k0, CAUSE_EXC_MASK
    b stub_cause
    xori $k0, $k0, CAUSE_EXC_WATCH

    # Cruis'n World
    ipl3_word 0x800001BC, cheat_stub, CHEAT_STUB

stub_cause:
    bnezl $k1, 1f
    mtc0 $zero, C0_WATCH_LO     # the watch would survive a reset
1:
    beqz $k0, stub_watch
    lui $k0, 0x8000
    b stub_check
    lw $k1, ENGINE_LAST($k0)

    # Banjo-Kazooie
    ipl3_word 0x800001D8, cheat_stub, CHEAT_STUB

    # The cheats begin with a word and end with its complement, unless the game wrote there
stub_check:
    lw $k0, ENGINE_ADDRESS($k0)
    lw $k1, 0($k1)
    lw $k0, -4($k0)
    xor $k1, $k1, $k0
    addiu $k1, $k1, 1
    beqz $k1, stub_run
    lui $k0, 0x8000
    b stub_restore
    lw $k1, ENGINE_ADDRESS($k0)

    # Banjo-Kazooie, Diddy Kong Racing, Kirby 64, 1080 Snowboarding, NBA Courtside
    ipl3_word 0x80000200, cheat_stub, CHEAT_STUB

stub_run:
    lw $k0, ENGINE_ADDRESS($k0)
    jr $k0
    nop

    # Get the cheats back from the spare copy. If it is gone too, leave the exceptions to the game.
stub_restore:
    sd $t0, SAVED($k0)          # games keep 64-bit values in registers
    sd $t1, (SAVED + 8)($k0)
    sd $t2, (SAVED + 16)($k0)
    lw $t0, SPARE_SIZE($k0)
    lw $t2, SPARE_SUM($k0)
    b restore_word
    lui $k0, CHEAT_SPARE >> 16

    # Banjo-Kazooie, Cruis'n World
    ipl3_word 0x8000022C, cheat_stub, CHEAT_STUB
    ipl3_word 0x80000234, cheat_stub, CHEAT_STUB
    ipl3_word 0x80000238, cheat_stub, CHEAT_STUB

    # The game writes the vector. Build "addiu base, base, MOVED - VECTOR" for the base register
    # of its store instruction and run it, so the game's code ends up at the moved vector.
stub_watch:
    mfc0 $k0, C0_EPC
    lw $k0, 0($k0)
    lui $k1, 0x03E0
    and $k0, $k0, $k1
    srl $k1, $k0, 5
    or $k0, $k0, $k1
    li $k1, 0x24000000 | ((CHEAT_MOVED_VECTOR - CHEAT_VECTOR) & 0xFFFF)
    or $k0, $k0, $k1
    lui $k1, 0xA000
    sw $k0, ADJUST($k1)
    addiu $k1, $k1, ADJUST
    jr $k1                      # uncached, the old instruction may be in the cache
    nop

    # Diddy Kong Racing, NBA Courtside, Cruis'n World
    ipl3_word 0x80000284, cheat_stub, CHEAT_STUB
    ipl3_word 0x8000028C, cheat_stub, CHEAT_STUB

restore_done:
    move $k1, $t2
    ld $t0, SAVED($k0)
    ld $t1, (SAVED + 8)($k0)
    beqz $k1, stub_run
    ld $t2, (SAVED + 16)($k0)
    mtc0 $zero, C0_WATCH_LO     # before the store to the vector, see cheat_early
    li $k1, JUMP(CHEAT_MOVED_VECTOR)
    b leave_to_game
    nop

    # Yoshi's Story, Cruis'n World
    ipl3_word 0x800002B8, cheat_stub, CHEAT_STUB

restore_word:
    lw $t1, (CHEAT_SPARE & 0xFFFF)($k0)
    addiu $k0, $k0, 4
    subu $t2, $t2, $t1
    sw $t1, -4($k1)
    sync_line -4, $k1
    addiu $t0, $t0, -4
    bnez $t0, restore_word
    addiu $k1, $k1, 4
    b restore_done
    lui $k0, 0x8000

    # Perfect Dark, Jet Force Gemini, Mickey's Speedway
    ipl3_word 0x800002E8, cheat_stub, CHEAT_STUB

leave_to_game:
    sw $k1, VECTOR($k0)
    sync_line VECTOR, $k0
    j CHEAT_MOVED_VECTOR
    nop

cheat_stub_end:
.org cheat_stub + CHEAT_STUB_MAX_SIZE     # fails if the code is larger



# Used until the game has written its vectors, for games that load that code later. Sets WatchLo again
# every few microseconds. osInitialize reads the PIF RAM between clearing WatchLo and writing the
# vectors. That takes longer than the timer, so the watch is always back in time.
cheat_early:
    mfc0 $k0, C0_CAUSE
    andi $k0, $k0, CAUSE_EXC_MASK

    # A store to the watched address while the watch is on would raise it again after the eret
    beqz $k0, early_timer       # may only change $k0, the game may not have a handler yet
    mtc0 $zero, C0_WATCH_LO
    lui $k1, 0x8000
    mfc0 $k0, C0_STATUS
    ori $k0, $k0, STATUS_IE_IM7
    xori $k0, $k0, STATUS_IE_IM7
    mtc0 $k0, C0_STATUS
    mtc0 $zero, C0_COMPARE
    lw $k0, EARLY_JUMP($k1)
    sw $k0, VECTOR($k1)
    sync_line VECTOR, $k1
    li $k0, WATCH_VECTOR
.org cheat_early + (EARLY_JUMP - (CHEAT_EARLY & 0xFFFF))
    j STUB_CODE
    mtc0 $k0, C0_WATCH_LO

    # Yoshi's Story, Cruis'n World
    ipl3_word 0x80000164, cheat_early, CHEAT_EARLY

early_timer:
    mfc0 $k0, C0_COUNT
    addiu $k0, $k0, WATCH_TIMER_PERIOD
    mtc0 $k0, C0_COMPARE
    li $k0, WATCH_VECTOR
    mtc0 $k0, C0_WATCH_LO
    eret
cheat_early_end:
.org cheat_early + (CHEAT_VECTOR - CHEAT_EARLY)

.global cheat_patcher_end
cheat_patcher_end:
