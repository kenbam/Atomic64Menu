/**
 * @file favorites.c
 * @brief Add a game to the favorites from a list
 * @ingroup menu
 */

#include <string.h>

#include "favorites.h"
#include "sound.h"
#include "utils/fs.h"
#include "views/views.h"

static int find(const menu_t *menu, const char *path) {
    char game_id[ROM_STABLE_ID_LENGTH] = "";
    rom_info_get_stable_id_for_path_cached(path, game_id, sizeof(game_id));
    for (int i = 0; i < FAVORITES_COUNT; i++) {
        const bookkeeping_item_t *item = &menu->bookkeeping.favorite_items[i];
        if (item->bookkeeping_type == BOOKKEEPING_TYPE_EMPTY || !item->primary_path) {
            continue;
        }
        if (strcmp(path_get(item->primary_path), path) == 0 || (game_id[0] && strcmp(item->game_id, game_id) == 0)) {
            return i;
        }
    }
    return -1;
}

bool favorites_has(const menu_t *menu, const char *path) {
    return find(menu, path) >= 0;
}

void favorites_toggle(menu_t *menu, const char *path) {
    static const char *disk_extensions[] = { "ndd", NULL };
    int favorite = find(menu, path);
    if (favorite >= 0) {
        bookkeeping_favorite_remove(&menu->bookkeeping, favorite);
    } else if (menu->bookkeeping.favorite_items[FAVORITES_COUNT - 1].bookkeeping_type != BOOKKEEPING_TYPE_EMPTY) {
        menu_show_error(menu, "The favorites are full.\n\nRemove one first.");
        return;
    } else if (file_is_missing(path)) {
        menu_show_error(menu, "This game is no longer on the SD card.");
        return;
    } else {
        path_t *item = path_create(path);
        bool is_disk = file_has_extensions((char *)path, disk_extensions);
        bookkeeping_favorite_add(&menu->bookkeeping, item, NULL, is_disk ? BOOKKEEPING_TYPE_DISK : BOOKKEEPING_TYPE_ROM);
        path_free(item);
    }
    sound_play_effect(SFX_SETTING);
}
