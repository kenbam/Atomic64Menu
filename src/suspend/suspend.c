/**
 * @file suspend.c
 * @brief Prepares a game for the panel
 * @ingroup suspend
 */

#include <string.h>
#include <libdragon.h>

#include "boot/boot.h"
#include "boot/cheat_engine.h"
#include "boot/cheats.h"
#include "flashcart/flashcart.h"
#include "flashcart/flashcart_utils.h"
#include "resident/layout.h"
#include "suspend.h"
#include "tested_games.h"

#define ROM_ADDRESS             (0x10000000)
#define MEMORY_SIZE             (0x800000)

extern const uint8_t suspend_watch[];
extern const uint32_t suspend_stub[];
extern const uint32_t suspend_transfer[];
extern const uint32_t suspend_guard[];
extern const uint32_t suspend_panel[];

_Static_assert((STUB_ADDRESS == CHEAT_STUB) && (STUB_MAX_SIZE == CHEAT_STUB_MAX_SIZE), "cheat_patcher copies the stub");


const char *suspend_get_obstacle (const char game_code[4], size_t rom_size) {
    if (!flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL)) {
        return "Your flashcart can't do this.";
    }
    if (!is_memory_expanded()) {
        return "This needs the Expansion Pak.";
    }
    if (rom_size > (RESIDENT_CART_ADDRESS - ROM_ADDRESS)) {
        return "This game is too large for it.";
    }
    if (suspend_is_impossible_game(game_code)) {
        return "This game can't have the menu.\n\nIt uses the memory that the menu needs.";
    }
    return NULL;
}

void suspend_stage (void) {
    boot_tv_type_t tv_type = BOOT_TV_TYPE_NTSC;
    switch (get_tv_type()) {
        case TV_PAL: tv_type = BOOT_TV_TYPE_PAL; break;
        case TV_MPAL: tv_type = BOOT_TV_TYPE_MPAL; break;
        default: break;
    }
    pi_dma_write_data((void *) (suspend_guard), (void *) (GUARD_CART_ADDRESS), GUARD_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_transfer), (void *) (TRANSFER_COPY_ADDRESS), TRANSFER_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_watch), (void *) (WATCH_COPY_ADDRESS), WATCH_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_panel), (void *) (PANEL_CART_ADDRESS), PANEL_SIZE);
    io_write(PANEL_CART_ADDRESS + PANEL_CONFIG_OFFSET, tv_type);
}

bool suspend_install (cic_type_t cic_type) {
    if (!cheats_patch_ipl3(cic_type, CHEAT_PATCHER_ADDRESS)) {
        return false;
    }

    // The patcher of the cheats, with another exception handler and the transfer code as its engine
    uint32_t *patcher = (uint32_t *) (CHEAT_PATCHER_ADDRESS);
    size_t patcher_words = cheat_patcher_end - cheat_patcher;
    memcpy(patcher, cheat_patcher, patcher_words * sizeof(uint32_t));
    memcpy(patcher + (cheat_stub - cheat_patcher), suspend_stub, STUB_MAX_SIZE);
    memcpy((void *) (CHEAT_ENGINE_SOURCE), suspend_transfer, TRANSFER_MAX_SIZE);

    cheat_patcher_params_t *params = (cheat_patcher_params_t *) (patcher + patcher_words);
    *params = (cheat_patcher_params_t) { .memory_size = MEMORY_SIZE, .engine_size = TRANSFER_MAX_SIZE, .stub_size = STUB_MAX_SIZE };
    cheat_boot_write_t *boot_write = (cheat_boot_write_t *) (params + 1);
    for (size_t i = 0; i < WATCH_MAX_SIZE; i++) {
        *boot_write++ = (cheat_boot_write_t) { .address = WATCH_ADDRESS + i, .value = suspend_watch[i] };
    }
    boot_write->address = 0;

    size_t patcher_size = (uint32_t) (boot_write + 1) - (uint32_t) (patcher);
    data_cache_hit_writeback((void *) (CHEAT_ENGINE_SOURCE), TRANSFER_MAX_SIZE);
    data_cache_hit_writeback(patcher, patcher_size);
    inst_cache_hit_invalidate(patcher, patcher_size);
    return true;
}
