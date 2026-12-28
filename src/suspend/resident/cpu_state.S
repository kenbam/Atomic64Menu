# Floating point registers and TLB for a state.
#
# Based on SC64 Save States by John Steinmeyer, state.S.
# https://github.com/john-steinmeyer/sc64-savestates, commit 53e1ff9a
# Changed: separate arguments, only for games with 32 floating point registers of 64 bits or 16 of them,
# and without the part that starts the restored game.

#define C0_INDEX                $0
#define C0_ENTRY_LO_0           $2
#define C0_ENTRY_LO_1           $3
#define C0_PAGE_MASK            $5
#define C0_ENTRY_HI             $10
#define C0_STATUS               $12
#define STATUS_CP1              0x2000          /* upper half */
#define STATUS_FR               0x0400
#define TLB_ENTRIES             32

.set noat
.set noreorder

.section .text.cpu_state, "ax", %progbits

# uint32_t fpu_save(uint64_t registers[32]): returns FCR31
.global fpu_save
fpu_save:
    .set push
    .set hardfloat
    mfc0 $t0, C0_STATUS
    lui $t1, STATUS_CP1
    or $t1, $t1, $t0
    mtc0 $t1, C0_STATUS
    nop
    nop
    nop
    nop
    cfc1 $v0, $31
.irp register, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30
    sdc1 $f\register, (8 * \register)($a0)
.endr
    lui $t1, STATUS_FR
    and $t1, $t1, $t0
    beqz $t1, 1f                # the odd ones are halves of the others
    nop
.irp register, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31
    sdc1 $f\register, (8 * \register)($a0)
.endr
1:
    mtc0 $t0, C0_STATUS
    nop
    nop
    jr $ra
    nop

# void fpu_load(const uint64_t registers[32], uint32_t fcr31, uint32_t status): also sets the status of the CPU
.global fpu_load
fpu_load:
    lui $t1, STATUS_CP1
    or $t1, $t1, $a2
    mtc0 $t1, C0_STATUS
    nop
    nop
    nop
    nop
    ctc1 $a1, $31
    nop
.irp register, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30
    ldc1 $f\register, (8 * \register)($a0)
.endr
    lui $t1, STATUS_FR
    and $t1, $t1, $a2
    beqz $t1, 1f
    nop
.irp register, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31
    ldc1 $f\register, (8 * \register)($a0)
.endr
1:
    mtc0 $a2, C0_STATUS
    nop
    nop
    jr $ra
    nop
    .set pop

# void tlb_save(uint32_t entries[32][4])
.global tlb_save
tlb_save:
    mfc0 $t6, C0_ENTRY_HI       # tlbr changes it
    move $t0, $zero
    li $t7, TLB_ENTRIES
1:
    mtc0 $t0, C0_INDEX
    nop
    nop
    tlbr
    nop
    nop
    mfc0 $t2, C0_PAGE_MASK
    mfc0 $t3, C0_ENTRY_HI
    mfc0 $t4, C0_ENTRY_LO_0
    mfc0 $t5, C0_ENTRY_LO_1
    sw $t2, 0($a0)
    sw $t3, 4($a0)
    sw $t4, 8($a0)
    sw $t5, 12($a0)
    addiu $t0, $t0, 1
    bne $t0, $t7, 1b
    addiu $a0, $a0, 16
    mtc0 $t6, C0_ENTRY_HI
    nop
    jr $ra
    nop

# void tlb_load(const uint32_t entries[32][4], uint32_t entry_hi)
# Two entries for the same address would shut the TLB down. So each one first gets an address at the top of
# the memory, which no game uses.
.global tlb_load
tlb_load:
    move $t0, $zero
    li $t7, TLB_ENTRIES
    lui $t2, 0xFFC0
    mtc0 $zero, C0_PAGE_MASK
    mtc0 $zero, C0_ENTRY_LO_0
    mtc0 $zero, C0_ENTRY_LO_1
1:
    mtc0 $t0, C0_INDEX
    mtc0 $t2, C0_ENTRY_HI
    nop
    nop
    tlbwi
    nop
    nop
    addiu $t0, $t0, 1
    bne $t0, $t7, 1b
    addiu $t2, $t2, 0x2000
    move $t0, $zero
2:
    lw $t2, 0($a0)
    lw $t3, 4($a0)
    lw $t4, 8($a0)
    lw $t5, 12($a0)
    mtc0 $t0, C0_INDEX
    mtc0 $t2, C0_PAGE_MASK
    mtc0 $t3, C0_ENTRY_HI
    mtc0 $t4, C0_ENTRY_LO_0
    mtc0 $t5, C0_ENTRY_LO_1
    nop
    nop
    tlbwi
    nop
    nop
    addiu $t0, $t0, 1
    bne $t0, $t7, 2b
    addiu $a0, $a0, 16
    mtc0 $a1, C0_ENTRY_HI
    nop
    jr $ra
    nop
