/**
 * @file panel_auto.c
 * @brief Goes through the plan of the PC in the menu
 * @ingroup suspend
 */

#include <string.h>

#include <libdragon.h>

#include "flashcart/cart_memory.h"
#include "auto.h"
#include "menu/menu.h"
#include "menu/save_path.h"
#include "menu/sound.h"
#include "menu/views/views.h"
#include "panel_auto.h"
#include "suspend/resident/layout.h"
#include "utils/fs.h"

#define STATUS_CART(member)     (AUTO_STATUS_ADDRESS + offsetof(auto_status_t, member))
#define SETTLE_FRAMES           (90)
#define ALIVE_FRAMES            (30)
#define SAVE_T0                 (0xFF480000)    // sd $t0, saved_t0($k0), behind the branch to check_buttons
#define IS_BRANCH(word)         (((word) >> 16) == 0x1000)
#define JUMP(address)           (0x08000000 | (((address) & 0x0FFFFFFF) >> 2))

extern const uint8_t auto_blob[], auto_blob_end[];

static auto_plan_t plan __attribute__((aligned(16)));
static uint8_t blob[AUTO_RAM_SIZE] __attribute__((aligned(16)));
static bool has_plan, is_staged, has_opened_page, is_over;
static int frames;


static void note (uint32_t what, uint32_t a, uint32_t b) {
    uint32_t number = io_read(STATUS_CART(notes));
    if (number >= AUTO_NOTES_MAX) {
        return;
    }
    const auto_note_t note = { .number = number + 1, .what = what, .ticks = TICKS_READ(), .a = a, .b = b };
    const uint32_t *words = (const uint32_t *) (&note);
    for (int i = sizeof(note) / sizeof(uint32_t) - 1; i >= 0; i--) {
        io_write(AUTO_NOTES_ADDRESS + number * sizeof(note) + i * sizeof(uint32_t), words[i]);
    }
    io_write(STATUS_CART(notes), number + 1);
}

void panel_auto_init (menu_t *menu) {
    data_cache_hit_writeback_invalidate(&plan, sizeof(plan));
    dma_read(&plan, AUTO_PLAN_ADDRESS, (sizeof(plan) + 7) & ~7);
    has_plan = plan.magic == AUTO_PLAN_MAGIC && plan.version == AUTO_VERSION && plan.runs <= AUTO_RUNS_MAX && plan.steps <= AUTO_STEPS_MAX;
    if (!has_plan) {
        return;
    }
    if (io_read(STATUS_CART(magic)) != AUTO_STATUS_MAGIC || io_read(STATUS_CART(id)) != plan.id) {
        for (uint32_t i = 0; i < sizeof(auto_status_t); i += sizeof(uint32_t)) {
            io_write(AUTO_STATUS_ADDRESS + i, 0);
        }
        io_write(STATUS_CART(id), plan.id);
        io_write(STATUS_CART(magic), AUTO_STATUS_MAGIC);
    }
    io_write(STATUS_CART(boots), io_read(STATUS_CART(boots)) + 1);
    note(AUTO_MENU_STARTED, cart_memory_is_kept(), menu->suspend_failure);
}

static void keep_picture (void) {
    uint32_t start = *VI_ORIGIN & 0x00FFFFFF & ~7;
    dma_wait();
    dma_write_raw_async((void *) (0x80000000 | start), AUTO_MENU_PICTURE_ADDRESS, AUTO_MENU_PICTURE_SIZE);
    dma_wait();
}

/** The console stays like this until the PC switches it off. */
static void end (uint32_t what, uint32_t a, uint32_t b) {
    keep_picture();
    note(what, a, b);
    is_over = true;
}

static void open_page (menu_t *menu, const auto_run_t *run) {
    path_free(menu->load.rom_path);
    menu->load.rom_path = path_init(menu->storage_prefix, (char *) (run->path));
    if ((run->flags & AUTO_NEW_SAVE) && strncmp(run->path, AUTO_FOLDER, strlen(AUTO_FOLDER)) == 0) {
        path_t *save = save_path_create(menu->load.rom_path, "sav", menu->settings.use_saves_folder, "");
        file_delete(path_get(save));
        path_free(save);
    }
    menu->load.load_history_id = menu->load.load_favorite_id = -1;
    menu->load.back_mode = MENU_MODE_BROWSER;
    menu->next_mode = MENU_MODE_LOAD_ROM;
    has_opened_page = true;
}

void panel_auto_poll (menu_t *menu) {
    static uint32_t alive = 0;
    static menu_mode_t last_mode = MENU_MODE_NONE;
    if (!has_plan) {
        return;
    }
    if (++alive % ALIVE_FRAMES == 0) {
        io_write(STATUS_CART(view), menu->mode);
        io_write(STATUS_CART(underruns), sound_get_underruns());
        io_write(STATUS_CART(alive), alive);
    }
    frames = (menu->mode == last_mode) ? frames + 1 : 0;
    last_mode = menu->mode;
    if (is_over || frames < SETTLE_FRAMES) {
        return;
    }

    uint32_t run = io_read(STATUS_CART(run));
    if (menu->mode == MENU_MODE_SUSPENDED) {
        uint32_t step, err;
        view_suspended_get_result(&step, &err);
        end(AUTO_MENU_KEPT, step, err);
    } else if (menu->mode == MENU_MODE_LOAD_ROM) {
        uint32_t page = view_load_rom_get_page();
        if (!page) {
            return;
        }
        bool goes_on = page & PANEL_AUTO_PAGE_GOES_ON;
        if ((page & (PANEL_AUTO_PAGE_FAILURE | PANEL_AUTO_PAGE_QUESTION)) || goes_on != (bool) (plan.run[run].flags & AUTO_MUST_GO_ON)) {
            end(AUTO_MENU_STUCK, menu->mode, page);
            return;
        }
        keep_picture();
        note(AUTO_MENU_PAGE, page, run);
        menu->actions.enter = true;
        frames = 0;
    } else if (menu_is_tab(menu->mode) && !has_opened_page && run < plan.runs) {
        open_page(menu, &plan.run[run]);
    } else if (menu_is_tab(menu->mode)) {
        end(AUTO_MENU_IDLE, menu->mode, 0);
    } else {
        end(AUTO_MENU_STUCK, menu->mode, 0);
    }
}

void panel_auto_stage (bool goes_on) {
    uint32_t number = io_read(STATUS_CART(run));
    if (!has_plan || !has_opened_page || number >= plan.runs) {
        return;
    }
    const auto_run_t *run = &plan.run[number];
    memcpy(blob, auto_blob, auto_blob_end - auto_blob);
    auto_ram_t *ram = (auto_ram_t *) (blob);
    // A game that goes on gets its own back with its memory, and only watches until then
    if (!goes_on && run->first_step + run->steps <= plan.steps) {
        ram->steps = run->steps;
        ram->paks_are_copies = run->flags & AUTO_PAKS_ARE_COPIES;
        memcpy(ram->list, &plan.step[run->first_step], run->steps * sizeof(auto_step_t));
    }
    note(AUTO_MENU_STARTS_GAME, number, goes_on);
    // Never the number that the panel saw before
    io_write(STATUS_CART(opened), ((plan.id & 0xFFFF) + number + 1) << 12);
    io_write(STATUS_CART(run), number + 1);
    is_staged = true;
}

void panel_auto_lead (uint32_t *stub) {
    if (!is_staged) {
        return;
    }
    for (size_t i = 0; i < STUB_MAX_SIZE / sizeof(uint32_t) - 1; i++) {
        if (IS_BRANCH(stub[i]) && (stub[i + 1] & 0xFFFF0000) == SAVE_T0) {
            auto_ram_t *ram = (auto_ram_t *) (blob);
            ram->stub_address = STUB_ADDRESS + (i + 1 + (int16_t) (stub[i])) * sizeof(uint32_t);
            stub[i] = JUMP((uint32_t) (ram->step_entry));
        }
    }
}

void panel_auto_install (void) {
    if (!is_staged) {
        return;
    }
    memcpy((void *) (AUTO_RAM_ADDRESS), blob, AUTO_RAM_SIZE);
    for (uint32_t address = AUTO_RAM_ADDRESS + AUTO_RAM_SIZE; address < AUTO_RAM_END; address += sizeof(uint32_t)) {
        *(uint32_t *) (address) = AUTO_PATTERN | (address & 0xFFFF);
    }
    data_cache_hit_writeback((void *) (AUTO_RAM_ADDRESS), AUTO_RAM_END - AUTO_RAM_ADDRESS);
    inst_cache_hit_invalidate((void *) (AUTO_RAM_ADDRESS), AUTO_RAM_SIZE);
}
