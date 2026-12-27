# The pieces made by resident.ld

#include "resident/layout.h"

.macro piece name, file, size
    .balign 16
.global \name
\name:
    .incbin "\file"
    .org \name + \size
.endm

.section .rodata.resident, "a", %progbits
    piece suspend_watch, "resident.watch", WATCH_MAX_SIZE
    piece suspend_stub, "resident.stub", STUB_MAX_SIZE
    piece suspend_transfer, "resident.transfer", TRANSFER_MAX_SIZE
    piece suspend_guard, "resident.guard", GUARD_MAX_SIZE
    piece suspend_panel, "resident.panel", PANEL_SIZE
    piece suspend_state, "state.panel", PANEL_SIZE
    piece suspend_state_more, "state.more", STATE_MORE_SIZE
