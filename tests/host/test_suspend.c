#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define data_cache_hit_writeback(address, size) ((void) (address), (void) (size))
#define inst_cache_hit_invalidate(address, size) ((void) (address), (void) (size))

typedef enum { TV_PAL, TV_NTSC, TV_MPAL } tv_type_t;

static bool has_feature = true;
static bool has_expansion_pak = true;

static tv_type_t get_tv_type (void) { return TV_NTSC; }
static bool is_memory_expanded (void) { return has_expansion_pak; }
static uint32_t io_read (uint32_t address) { return 0; }
static void io_write (uint32_t address, uint32_t value) {}

#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#define fopen open_panel_file
static FILE *open_panel_file (const char *path, const char *mode);
#include "suspend/suspend.c"
#undef fopen
#include "suspend/tested_games.c"
#include "suspend/auto/auto.h"

uint32_t cheat_patcher[1], cheat_patcher_end[1], cheat_stub[1];

bool cheats_patch_ipl3 (cic_type_t cic_type, uint32_t target) { return false; }
bool flashcart_has_feature (flashcart_features_t feature) { return has_feature; }

// In the order of resident_code.S
static const struct { uint32_t address, size; } parts[] = {
    { WATCH_COPY_ADDRESS, WATCH_MAX_SIZE }, { STUB_COPY_ADDRESS, STUB_MAX_SIZE }, { TRANSFER_COPY_ADDRESS, TRANSFER_MAX_SIZE },
    { GUARD_CART_ADDRESS, GUARD_MAX_SIZE }, { PANEL_CART_ADDRESS, PANEL_SIZE }, { STATE_CODE_CART_ADDRESS, PANEL_SIZE },
    { STATE_MORE_CART_ADDRESS, STATE_MORE_SIZE }, { LETTERS_CART_ADDRESS, LETTERS_MAX_SIZE },
};
#define PARTS   (int) (sizeof(parts) / sizeof(parts[0]))
static size_t written_code = 0;
void pi_dma_write_data (void *src, void *dst, size_t length) {
    // Each part of the file goes to its own place
    int part = 0;
    while (part < PARTS && parts[part].address != (uintptr_t) (dst)) {
        part++;
    }
    assert(part < PARTS && length == parts[part].size);
    assert(((uint8_t *) (src))[0] == part && ((uint8_t *) (src))[length - 1] == part);
    written_code += length;
}

static size_t panel_file_size = 0;
static FILE *open_panel_file (const char *path, const char *mode) {
    FILE *f = tmpfile();
    size_t end = 0;
    int part = -1;
    for (size_t i = 0; i < panel_file_size; i++) {
        if (i == end) {
            end += parts[++part].size;
        }
        fputc(part, f);
    }
    rewind(f);
    return f;
}

#define LIBULTRA_VARIABLES      (0x80000300)
#define LIBULTRA_VARIABLES_END  (0x8000035C)
#define MEMORY_SIZE_X105        (0x800003F0)

_Static_assert(WATCH_ADDRESS + WATCH_MAX_SIZE <= 0x80000100, "watch");
_Static_assert(STUB_ADDRESS + STUB_MAX_SIZE <= LIBULTRA_VARIABLES, "stub");
_Static_assert(TRANSFER_ADDRESS >= LIBULTRA_VARIABLES_END, "transfer");
_Static_assert(TRANSFER_ADDRESS + TRANSFER_MAX_SIZE <= MEMORY_SIZE_X105, "transfer");
_Static_assert(PANEL_ADDRESS + PANEL_SIZE == 0x80800000, "panel");
_Static_assert(GUARD_CART_ADDRESS + GUARD_MAX_SIZE <= TRANSFER_COPY_ADDRESS, "guard");
_Static_assert(TRANSFER_COPY_ADDRESS + TRANSFER_MAX_SIZE <= WATCH_COPY_ADDRESS, "copies");
_Static_assert(WATCH_COPY_ADDRESS + WATCH_MAX_SIZE <= STUB_COPY_ADDRESS, "copies");
_Static_assert(STUB_COPY_ADDRESS + STUB_MAX_SIZE <= PANEL_CART_ADDRESS, "copies");
_Static_assert(PANEL_CART_ADDRESS + PANEL_SIZE <= STATE_CODE_CART_ADDRESS, "panel in the cartridge");
_Static_assert(STATE_CODE_CART_ADDRESS + PANEL_SIZE <= STATE_MORE_CART_ADDRESS, "code for states");
_Static_assert(STATE_MORE_CART_ADDRESS + STATE_MORE_SIZE <= LEFT_GAME_CART_ADDRESS, "code for states");
_Static_assert(FAILURE_CART_ADDRESS + 4 <= ORIGIN_CART_ADDRESS && ORIGIN_CART_ADDRESS + sizeof(state_origin_t) <= SCRATCH_CART_ADDRESS, "words for the menu");
_Static_assert(SCRATCH_CART_ADDRESS + SCRATCH_SIZE <= SCREEN_CART_ADDRESS, "scratch");
_Static_assert(SCRATCH_ADDRESS + SCRATCH_SIZE == PANEL_ADDRESS, "scratch");
_Static_assert(SCREEN_CART_ADDRESS + SCREEN_CART_SIZE <= LETTERS_CART_ADDRESS, "picture");
_Static_assert(LETTERS_CART_ADDRESS + LETTERS_MAX_SIZE <= AUTO_PLAN_ADDRESS && AUTO_CART_END <= SAVE_CART_ADDRESS, "letters");

static const char *get_obstacle (size_t rom_size) { return suspend_get_obstacle("NSME", rom_size); }

int main (void) {
    const size_t mib = 1024 * 1024;
    assert(suspend_get_obstacle("NQ8P", 8 * mib) != NULL);
    assert(suspend_get_obstacle("NQBE", 8 * mib) == NULL);
    assert(get_obstacle(8 * mib) == NULL);
    assert(get_obstacle(63 * mib) == NULL);
    assert(get_obstacle(63 * mib + 1) != NULL);
    assert(get_obstacle(64 * mib) != NULL);
    assert(suspend_has_room(40 * mib) && !suspend_has_room(44 * mib));
    assert(!suspend_is_suspendable_game("NQ8E", 0));
    assert(is_listed((tested_game_t[]) { { "NSME", 0 }, { "", 0 } }, "NSME", 0));
    assert(!is_listed((tested_game_t[]) { { "NSME", 0 }, { "", 0 } }, "NSME", 1));
    has_expansion_pak = false;
    assert(get_obstacle(8 * mib) != NULL);
    has_expansion_pak = true;
    has_feature = false;
    assert(get_obstacle(8 * mib) != NULL);

    state_origin_t origin = { 0 };
    for (int i = 0; i < PARTS; i++) {
        panel_file_size += parts[i].size;
    }
    panel_file_size--;
    assert(!suspend_read_panel());
    panel_file_size++;
    assert(suspend_read_panel() && suspend_read_panel());
    suspend_stage(8 * mib, 0, true, false, &origin);
    assert(written_code == panel_file_size);
    return 0;
}
