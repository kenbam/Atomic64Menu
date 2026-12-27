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
#include "resident/config.h"
#include "resident/layout.h"
#include "resident/state_format.h"
#include "suspend.h"
#include "tested_games.h"

#define ROM_ADDRESS             (0x10000000)
#define MEMORY_SIZE             (0x800000)
// Frames. The game has to have set up its picture, sound and controllers.
#define GO_ON_MOMENTS           (60)
#define GO_ON_TRIES             (3600)

extern const uint8_t suspend_watch[];
extern const uint32_t suspend_stub[];
extern const uint32_t suspend_transfer[];
extern const uint32_t suspend_guard[];
extern const uint32_t suspend_panel[];
extern const uint32_t suspend_state[];
extern const uint32_t suspend_state_more[];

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

bool suspend_has_room (size_t rom_size) {
    return rom_size <= (STATE_CART_ADDRESS - ROM_ADDRESS);
}

bool suspend_has_left_game (void) {
    if (!flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL) || io_read(LEFT_GAME_CART_ADDRESS) != LEFT_GAME) {
        return false;
    }
    io_write(LEFT_GAME_CART_ADDRESS, 0);
    return true;
}

suspend_failure_t suspend_get_failure (void) {
    if (!flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL)) {
        return SUSPEND_NO_FAILURE;
    }
    uint32_t failure = io_read(FAILURE_CART_ADDRESS);
    io_write(FAILURE_CART_ADDRESS, 0);
    switch (failure) {
        case FAILURE_SUSPENDING: return SUSPEND_FAILED_SUSPENDING;
        case FAILURE_NOT_SUSPENDED: return SUSPEND_FAILED_GAME_WENT_ON;
        case FAILURE_GOING_ON: return SUSPEND_FAILED_GOING_ON;
        default: return SUSPEND_NO_FAILURE;
    }
}

void suspend_stage (size_t rom_size, size_t save_size, bool has_place, const char *places) {
    boot_tv_type_t tv_type = BOOT_TV_TYPE_NTSC;
    switch (get_tv_type()) {
        case TV_PAL: tv_type = BOOT_TV_TYPE_PAL; break;
        case TV_MPAL: tv_type = BOOT_TV_TYPE_MPAL; break;
        default: break;
    }
    const suspend_config_t config = {
        .tv_type = tv_type,
        .can_suspend = suspend_has_room(rom_size),
        .save_address = (save_size <= EEPROM_MAX_SIZE) ? EEPROM_CART_ADDRESS : SAVE_CART_ADDRESS,
        .save_size = save_size,
        .has_place = has_place,
    };

    pi_dma_write_data((void *) (suspend_guard), (void *) (GUARD_CART_ADDRESS), GUARD_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_transfer), (void *) (TRANSFER_COPY_ADDRESS), TRANSFER_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_watch), (void *) (WATCH_COPY_ADDRESS), WATCH_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_stub), (void *) (STUB_COPY_ADDRESS), STUB_MAX_SIZE);
    pi_dma_write_data((void *) (suspend_panel), (void *) (PANEL_CART_ADDRESS), PANEL_SIZE);
    pi_dma_write_data((void *) (suspend_state), (void *) (STATE_CODE_CART_ADDRESS), PANEL_SIZE);
    pi_dma_write_data((void *) (suspend_state_more), (void *) (STATE_MORE_CART_ADDRESS), STATE_MORE_SIZE);
    for (size_t i = 0; i < sizeof(config) / sizeof(uint32_t); i++) {
        uint32_t offset = PANEL_CONFIG_OFFSET + i * sizeof(uint32_t);
        io_write(PANEL_CART_ADDRESS + offset, ((const uint32_t *) (&config))[i]);
        io_write(STATE_CODE_CART_ADDRESS + offset, ((const uint32_t *) (&config))[i]);
    }

    uint32_t text[PLACES_LENGTH / sizeof(uint32_t)] = { 0 };
    strncpy((char *) (text), places, PLACES_LENGTH - 1);
    for (size_t i = 0; i < PLACES_LENGTH / sizeof(uint32_t); i++) {
        io_write(PLACES_CART_ADDRESS + i * sizeof(uint32_t), text[i]);
    }
}

/** Makes the exception handler look for a clean moment from the start. */
static void prepare_to_go_on (uint32_t *stub, uint32_t *transfer) {
    const uint32_t *change = suspend_guard + (GUARD_ARM_OFFSET / sizeof(uint32_t));
    for (int i = 0; i < GUARD_ARM_WORDS; i += 3) {
        stub[(change[i] - STUB_ADDRESS) / sizeof(uint32_t)] = change[i + 1];
    }
    uint32_t *mode = transfer + (TRANSFER_MODE_OFFSET / sizeof(uint32_t));
    mode[0] = MODE_CONTINUE;
    mode[1] = GO_ON_TRIES;
    mode[2] = GO_ON_MOMENTS;
}

bool suspend_install (cic_type_t cic_type, bool go_on) {
    if (!cheats_patch_ipl3(cic_type, CHEAT_PATCHER_ADDRESS)) {
        return false;
    }

    // The patcher of the cheats, with another exception handler and the transfer code as its engine
    uint32_t *patcher = (uint32_t *) (CHEAT_PATCHER_ADDRESS);
    size_t patcher_words = cheat_patcher_end - cheat_patcher;
    memcpy(patcher, cheat_patcher, patcher_words * sizeof(uint32_t));
    memcpy(patcher + (cheat_stub - cheat_patcher), suspend_stub, STUB_MAX_SIZE);
    memcpy((void *) (CHEAT_ENGINE_SOURCE), suspend_transfer, TRANSFER_MAX_SIZE);
    if (go_on) {
        prepare_to_go_on(patcher + (cheat_stub - cheat_patcher), (uint32_t *) (CHEAT_ENGINE_SOURCE));
    }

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
