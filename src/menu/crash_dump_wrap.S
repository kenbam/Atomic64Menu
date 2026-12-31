// Assertions and crashes of the RSP have no handler to register, so the linker sends their calls here (--wrap).

#ifdef FEATURE_CRASH_DUMP

    .set noreorder

.macro wrap name, kind
    .globl __wrap_\name
__wrap_\name:
    addiu $sp, $sp, -96
    sd $4, 32($sp)
    sd $5, 40($sp)
    sd $6, 48($sp)
    sd $7, 56($sp)
    sd $31, 64($sp)
    li $4, \kind
    move $6, $31
    jal crash_dump_write
     addiu $5, $sp, 96
    ld $4, 32($sp)
    ld $5, 40($sp)
    ld $6, 48($sp)
    ld $7, 56($sp)
    ld $31, 64($sp)
    j __real_\name
     addiu $sp, $sp, 96
.endm

    .text
    wrap debug_assert_func_f, 2
    wrap __rsp_crash, 3

#endif
