################################################################
# The last step of the MP3 decoder, for one channel and 576 samples.
#
# The CPU has turned the 32 bands of each moment into 32 values C0 to C31. A slot holds them as C16 to C31, C0, C15 to C1, so that
# samples 0 to 15 (forward) and 32 to 17 (back) use the same vectors. Each sample is the sum of 16 products, one per slot: this one
# and the 15 before it, in turns from the first and the second half of the slot.
################################################################

#include <rsp_queue.inc>

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand mp3_filter, 16
    RSPQ_EndOverlayHeader

    RSPQ_EmptySavedState

#define SLOT_SIZE       64
#define SLOTS_NEW       18
#define SLOTS_BEFORE    15

    # The window of minimp3, for samples 0-7, 8-15, 32-25 and 24-17. One row per slot. Rows 6 to 9 are a third and count three times,
    # because they don't fit in 16 bits. The first value of the third part is for sample 16.
    .align 4
WINDOW:
    .half 0, -1, -1, -1, -1, -1, -1, -2
    .half 29, 31, 35, 38, 41, 45, 49, 53
    .half 213, 218, 222, 225, 227, 228, 228, 227
    .half 459, 519, 581, 645, 711, 779, 848, 919
    .half 2037, 2000, 1952, 1893, 1822, 1739, 1644, 1535
    .half 5153, 5517, 5879, 6237, 6589, 6935, 7271, 7597
    .half 2191, 1986, 1763, 1520, 1259, 978, 679, 361
    .half 12496, 13112, 13725, 14335, 14940, 15539, 16130, 16712
    .half 25013, 24997, 24952, 24877, 24771, 24636, 24472, 24278
    .half -12496, -11880, -11264, -10649, -10037, -9430, -8827, -8231
    .half 6574, 7134, 7640, 8092, 8492, 8840, 9139, 9389
    .half -5153, -4788, -4425, -4063, -3705, -3351, -3004, -2663
    .half 2037, 2063, 2080, 2087, 2085, 2075, 2057, 2032
    .half -459, -401, -347, -294, -244, -197, -153, -111
    .half 213, 208, 202, 196, 190, 183, 176, 169
    .half -29, -26, -24, -21, -19, -17, -16, -14
    .half -2, -2, -2, -3, -3, -4, -4, -5
    .half 58, 63, 68, 73, 79, 85, 91, 97
    .half 224, 221, 215, 208, 200, 189, 177, 163
    .half 991, 1064, 1137, 1210, 1283, 1356, 1428, 1498
    .half 1414, 1280, 1131, 970, 794, 605, 402, 185
    .half 7910, 8209, 8491, 8755, 8998, 9219, 9416, 9585
    .half 23, -333, -707, -1100, -1511, -1939, -2385, -2847
    .half 17284, 17845, 18393, 18926, 19444, 19946, 20430, 20895
    .half 24056, 23807, 23530, 23226, 22897, 22543, 22165, 21763
    .half -7643, -7063, -6493, -5933, -5385, -4849, -4327, -3818
    .half 9592, 9750, 9863, 9935, 9966, 9959, 9916, 9838
    .half -2330, -2006, -1692, -1388, -1095, -814, -545, -288
    .half 2001, 1962, 1919, 1870, 1817, 1759, 1698, 1634
    .half -72, -36, -2, 29, 57, 83, 106, 127
    .half 161, 154, 147, 139, 132, 125, 117, 111
    .half -13, -11, -10, -9, -8, -7, -7, -6
    .half 0, 26, 24, 21, 19, 17, 16, 14
    .half 104, 208, 202, 196, 190, 183, 176, 169
    .half 0, 401, 347, 294, 244, 197, 153, 111
    .half 1567, 2063, 2080, 2087, 2085, 2075, 2057, 2032
    .half 0, 4788, 4425, 4063, 3705, 3351, 3004, 2663
    .half 9727, 7134, 7640, 8092, 8492, 8840, 9139, 9389
    .half 0, 11880, 11264, 10649, 10037, 9430, 8827, 8231
    .half 21340, 24997, 24952, 24877, 24771, 24636, 24472, 24278
    .half 0, -13112, -13725, -14335, -14940, -15539, -16130, -16712
    .half -3325, 1986, 1763, 1520, 1259, 978, 679, 361
    .half 0, -5517, -5879, -6237, -6589, -6935, -7271, -7597
    .half -45, 2000, 1952, 1893, 1822, 1739, 1644, 1535
    .half 0, -519, -581, -645, -711, -779, -848, -919
    .half 146, 218, 222, 225, 227, 228, 228, 227
    .half 0, -31, -35, -38, -41, -45, -49, -53
    .half -5, -1, -1, -1, -1, -1, -1, -2
    .half 13, 11, 10, 9, 8, 7, 7, 6
    .half 161, 154, 147, 139, 132, 125, 117, 111
    .half 72, 36, 2, -29, -57, -83, -106, -127
    .half 2001, 1962, 1919, 1870, 1817, 1759, 1698, 1634
    .half 2330, 2006, 1692, 1388, 1095, 814, 545, 288
    .half 9592, 9750, 9863, 9935, 9966, 9959, 9916, 9838
    .half 7643, 7063, 6493, 5933, 5385, 4849, 4327, 3818
    .half 24056, 23807, 23530, 23226, 22897, 22543, 22165, 21763
    .half -17284, -17845, -18393, -18926, -19444, -19946, -20430, -20895
    .half 23, -333, -707, -1100, -1511, -1939, -2385, -2847
    .half -7910, -8209, -8491, -8755, -8998, -9219, -9416, -9585
    .half 1414, 1280, 1131, 970, 794, 605, 402, 185
    .half -991, -1064, -1137, -1210, -1283, -1356, -1428, -1498
    .half 224, 221, 215, 208, 200, 189, 177, 163
    .half -58, -63, -68, -73, -79, -85, -91, -97
    .half -2, -2, -2, -3, -3, -4, -4, -5

    .bss
    .align 4
SLOTS:  .ds.b (SLOTS_BEFORE + SLOTS_NEW) * SLOT_SIZE
OUT:    .ds.b 33 * 4
    .align 4

    .text

    #define before      a0      // The 15 slots before, in RDRAM
    #define slots       a1      // The new slots
    #define out         a2      // Where the samples go
    #define flags       a3      // 1: leave room for a second channel. 2: this is the second one.

    #define slot        s1
    #define left        s2
    #define channel     s3      // First sample of this channel in OUT
    #define step        s5      // Bytes from one sample to the next
    #define values      s6
    #define first       s7      // The first of the 8 values is read again from here, see below
    #define window      t3
    #define sample      t4
    #define size        t5
    #define stride      t6

    #define v_sum       $v29

.macro load value, factor, row
    .if (\row & 1)
        lqv \value, 0, 32 - \row * SLOT_SIZE, values
        lsv \value, 0, -SLOT_SIZE, first
        addiu first, -2 * SLOT_SIZE
    .else
        lqv \value, 0, -\row * SLOT_SIZE, values
    .endif
    lqv \factor, 0, \row * 16, window
.endm

    .func mp3_filter
mp3_filter:
    move s0, before
    li s4, %lo(SLOTS)
    jal DMAInAsync
    li t0, DMA_SIZE(SLOTS_BEFORE * SLOT_SIZE, 1)
    move s0, slots
    li s4, %lo(SLOTS) + SLOTS_BEFORE * SLOT_SIZE
    jal DMAIn
    li t0, DMA_SIZE(SLOTS_NEW * SLOT_SIZE, 1)

    andi t0, flags, 1
    li stride, 2
    sllv stride, stride, t0
    sll size, stride, 5
    addiu size, -1
    andi channel, flags, 2
    addiu channel, %lo(OUT)
    li slot, %lo(SLOTS) + SLOTS_BEFORE * SLOT_SIZE
    li left, SLOTS_NEW

next_slot:
    andi t0, flags, 2
    beqz t0, 1f
    move s0, out
    li s4, %lo(OUT)             # The first channel is there already
    jal DMAIn
    move t0, size
1:
    li window, %lo(WINDOW)
    move sample, channel
    move step, stride

    # Sample 0 needs C16 from every slot, where the others in this vector need the second half.
    move values, slot
    jal filter
    move first, slot
    addiu values, slot, 16
    jal filter
    addiu first, slot, 48

    sll t0, stride, 5
    addu sample, channel, t0
    subu step, zero, stride
    move values, slot
    jal filter
    addiu first, slot, 32
    addiu values, slot, 16
    jal filter
    addiu first, slot, 48

    # Sample 16 was calculated in the place of 32.
    sll t0, stride, 5
    addu t0, channel
    lhu t1, 0(t0)
    sll t0, stride, 4
    addu t0, channel
    sh t1, 0(t0)

    move s0, out
    li s4, %lo(OUT)
    jal DMAOut
    move t0, size
    addu out, size
    addiu out, 1
    addiu left, -1
    bnez left, next_slot
    addiu slot, SLOT_SIZE

    j RSPQ_Loop
    nop
    .endfunc

    # Eight samples. Goes on in window and sample.
    .func filter
filter:
    load $v01, $v11, 0
    load $v02, $v12, 1
    load $v03, $v13, 2
    vmulf v_sum, $v01, $v11
    load $v04, $v14, 3
    vmacf v_sum, $v02, $v12
    load $v05, $v15, 4
    vmacf v_sum, $v03, $v13
    load $v06, $v16, 5
    vmacf v_sum, $v04, $v14
    load $v01, $v11, 6
    vmacf v_sum, $v05, $v15
    load $v02, $v12, 7
    vmacf v_sum, $v06, $v16
    load $v03, $v13, 8
    vmacf v_sum, $v01, $v11
    vmacf v_sum, $v01, $v11
    vmacf v_sum, $v01, $v11
    load $v04, $v14, 9
    vmacf v_sum, $v02, $v12
    vmacf v_sum, $v02, $v12
    vmacf v_sum, $v02, $v12
    load $v05, $v15, 10
    vmacf v_sum, $v03, $v13
    vmacf v_sum, $v03, $v13
    vmacf v_sum, $v03, $v13
    load $v06, $v16, 11
    vmacf v_sum, $v04, $v14
    vmacf v_sum, $v04, $v14
    vmacf v_sum, $v04, $v14
    load $v01, $v11, 12
    vmacf v_sum, $v05, $v15
    load $v02, $v12, 13
    vmacf v_sum, $v06, $v16
    load $v03, $v13, 14
    vmacf v_sum, $v01, $v11
    load $v04, $v14, 15
    vmacf v_sum, $v02, $v12
    addiu window, 256
    vmacf v_sum, $v03, $v13
    vmacf v_sum, $v04, $v14

    ssv v_sum, 0, 0, sample
    addu sample, step
    ssv v_sum, 2, 0, sample
    addu sample, step
    ssv v_sum, 4, 0, sample
    addu sample, step
    ssv v_sum, 6, 0, sample
    addu sample, step
    ssv v_sum, 8, 0, sample
    addu sample, step
    ssv v_sum, 10, 0, sample
    addu sample, step
    ssv v_sum, 12, 0, sample
    addu sample, step
    ssv v_sum, 14, 0, sample
    jr ra
    addu sample, step
    .endfunc
