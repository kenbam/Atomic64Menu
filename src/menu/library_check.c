/**
 * @file library_check.c
 * @brief Compares the library with the games on the card
 * @ingroup menu
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <fatfs/ff.h>
#include <libdragon.h>

#include "card_walk.h"
#include "discover_shelves.h"
#include "flashcart/sector_cache.h"
#include "game_type.h"
#include "library_check.h"
#include "library_index.h"
#include "library_maker.h"
#include "utils/fs.h"

#define SLICE_US            (3000)      // It starts nothing new after this. A game takes about 2 ms.
#define SLOW_SLICE_US       (500)       // One game, or a few of the other steps
#define STALL_US            (8000)      // The card was busy, or a folder is large. Late frames are far apart then.
#define RESTS               (6)         // Times as long
#define RETRY_US            (1000000)   // After a read error of the library. Doubles each time.
#define RETRY_MAX_US        (16000000)
#define SHOW_US             (2000000)   // New games come to the screen this often, as Discover fills its rows again
#define SHOW_FIRST_US       (500000)    // Until then Discover is empty
#define FAILED_FOLDERS_MAX  (16)
#define PATH_SIZE           (512)

typedef enum {
    CHECK_WAITING,
    CHECK_WALKING,
    CHECK_FINISHING,
    CHECK_DONE,
    CHECK_STOPPED,          // Until the menu starts again
} check_t;

/** Of a game */
enum { STATE_MISSING = 1, STATE_FOUND = 2 };

static check_t check = CHECK_WAITING;
static uint8_t *states = NULL;          // For as many games as there can be, because the library grows
static int missing_count = 0;
static int found_count = 0;
static int first_new = 0;               // The games from here on were just found, so they are there
static uint64_t shown_at = 0;
static card_walk_t walk;
static char *failed_folders[FAILED_FOLDERS_MAX];    // Nobody knows what is in them
static int failed_count = 0;            // Can be more than fit
static char prefix[16];
static char result[32];                 // For library_check_take_result()
static bool leaves_out = false;         // Games that did not fit into memory

static void continue_loading (void) {
    static uint64_t wait = RETRY_US;
    static uint64_t failed_at = 0;
    uint64_t now = get_ticks_us();
    if (failed_at != 0 && now - failed_at < wait) {
        return;
    }
    if (library_index_continue()) {
        failed_at = 0;
        wait = RETRY_US;
    } else {
        wait = failed_at != 0 && wait < RETRY_MAX_US ? 2 * wait : wait;
        failed_at = now;
    }
}

static void set_missing (int game, bool is_missing) {
    if (library_check_is_missing(game) != is_missing) {
        missing_count += is_missing ? 1 : -1;
        states[game] ^= STATE_MISSING;
        library_index_forget_twins(game);
    }
}

/** As in the library */
static const char *from_root (const char *path) {
    path = strip_fs_prefix((char *)path);
    return path + (path[0] == '/');
}

static void note_failure (const char *folder, bool is_permanent) {
    if (failed_count < FAILED_FOLDERS_MAX) {
        failed_folders[failed_count] = strdup(from_root(folder));
    }
    failed_count++;
}

static void forget_failures (void) {
    for (int i = 0; i < failed_count && i < FAILED_FOLDERS_MAX; i++) {
        free(failed_folders[i]);
    }
    failed_count = 0;
}

static bool may_be_in_failed_folder (const char *path) {
    for (int i = 0; i < failed_count; i++) {
        const char *folder = i < FAILED_FOLDERS_MAX ? failed_folders[i] : NULL;
        size_t length = folder ? strlen(folder) : 0;
        if (length == 0 || (strncasecmp(path, folder, length) == 0 && path[length] == '/')) {
            return true;
        }
    }
    return false;
}

/** The same folders as in walk_games() of tools/covers/make_cover_pack.py. */
static bool is_searched_folder (const card_walk_t *walk) {
    const char *name = walk->directory.name;
    return name[0] != '.' && strcasecmp(name, "menu") != 0 && strcasecmp(name, "System Volume Information") != 0
        && strcasecmp(name, "$RECYCLE.BIN") != 0;
}

static void see_file (void) {
    const char *name = walk.directory.name;
    if ((!game_type_is_rom(name) && !game_type_is_disk(name)) || strcasecmp(name, "sc64menu.n64") == 0
        || strcasecmp(name, "N64FlashcartMenu.n64") == 0) {
        return;
    }
    char path[PATH_SIZE];
    const char *folder = from_root(walk.folder);
    if (snprintf(path, sizeof(path), "%s%s%s", folder, folder[0] ? "/" : "", name) >= (int)sizeof(path)) {
        return;
    }
    found_count++;
    int game = library_index_find_new(path);
    if (game >= 0) {
        set_missing(game, false);
        states[game] |= STATE_FOUND;
    }
    library_maker_found(path, &walk.directory);
}

/** The whole card was seen, so what was not found is gone. Except where the card could not be read. */
static void find_missing (void) {
    for (int i = 0; i < first_new; i++) {
        if (states[i] & STATE_FOUND) {
            continue;
        }
        const char *path = library_index_text(library_index_get(i)->path);
        const char *name = strrchr(path, '/');
        // FatFs lists a longer name as a short one, such as GAME~1.Z64, and see_file() leaves out longer paths.
        bool has_long_name = strlen(name ? name + 1 : path) >= sizeof(((FILINFO *)0)->fname) || strlen(path) >= PATH_SIZE;
        set_missing(i, !has_long_name && !may_be_in_failed_folder(path));
    }
}

static void start_walk (void) {
    walk.enters = is_searched_folder;
    walk.fails = note_failure;
    forget_failures();
    found_count = 0;
    first_new = library_index_all_count();
    for (int i = 0; i < library_index_max_count(); i++) {
        states[i] &= ~STATE_FOUND;
    }
    library_maker_start(prefix);
    card_walk_start(&walk, prefix);
    shown_at = get_ticks_us();
    check = CHECK_WALKING;
}

static void show_new_games (void) {
    library_index_publish();
    shown_at = get_ticks_us();
}

static void end_walk (void) {
    card_walk_stop(&walk);
    show_new_games();
    find_missing();
    if (missing_count > 0 && failed_count == 0) {
        library_maker_leave_out_missing();
    }
    library_maker_finish();
    check = CHECK_FINISHING;
}

static void tell_result (void) {
    int new_count = library_maker_get_new_count();
    leaves_out = library_maker_has_left_out();
    if (!leaves_out && new_count > 0) {
        const char *games = new_count == 1 ? "game" : "games";
        if (first_new == 0 && discover_has_suggestion(0)) {
            snprintf(result, sizeof(result), "%d %s in Discover", new_count, games);    // The first list shows the way there
        } else {
            snprintf(result, sizeof(result), "%d new %s", new_count, games);
        }
    }
}

void library_check_init (const char *storage_prefix) {
    snprintf(prefix, sizeof(prefix), "%s", storage_prefix);
}

static bool poll (bool slowly) {
    if (library_index_is_loading()) {
        continue_loading();
        return true;
    }
    if (check == CHECK_DONE || check == CHECK_STOPPED) {
        return true;
    }
    if (!states) {
        states = library_index_does_not_fit() ? NULL : calloc(library_index_max_count(), 1);
        if (!states) {
            // The file on the card is good, or may be. A new list would be the poorer one.
            leaves_out = true;
            check = CHECK_STOPPED;
            return true;
        }
    }
    static uint64_t rest_until = 0;
    uint64_t start = get_ticks_us();
    if (start < rest_until) {
        return false;
    }
    if (check == CHECK_WAITING) {
        start_walk();
    }
    do {
        library_maker_state_t maker = library_maker_step();
        if (maker == LIBRARY_MAKER_NEXT_FRAME) {
            break;
        }
        if (maker == LIBRARY_MAKER_GOES_ON) {
            continue;
        }
        if (check == CHECK_FINISHING) {
            tell_result();
            library_maker_stop();
            check = CHECK_DONE;
            return true;
        }
        if (card_walk_step(&walk)) {
            see_file();
        }
        if (!walk.running) {
            end_walk();
        }
    } while (get_ticks_us() - start < (slowly ? SLOW_SLICE_US : SLICE_US));
    if (check == CHECK_WALKING && library_index_count() != library_index_all_count()
        && get_ticks_us() - shown_at >= (library_index_count() == 0 ? SHOW_FIRST_US : SHOW_US)) {
        show_new_games();
    }
    uint64_t taken = get_ticks_us() - start;
    rest_until = slowly || taken > STALL_US ? start + (RESTS * taken) : 0;
    return false;
}

bool library_check_poll (bool slowly) {
    sector_cache_leave_stream(true);
    bool is_done = poll(slowly);
    sector_cache_leave_stream(false);
    return is_done;
}

static void start_again (void) {
    card_walk_stop(&walk);
    library_maker_stop();
    check = CHECK_WAITING;
}

void library_check_pause (void) {
    if (check == CHECK_WALKING || check == CHECK_FINISHING) {
        start_again();
    }
}

void library_check_stop (void) {
    if (check != CHECK_DONE) {
        card_walk_stop(&walk);
        library_maker_stop();
        check = CHECK_STOPPED;
    }
}

bool library_check_get_progress (char *out, size_t size) {
    bool shows = check < CHECK_DONE && !library_index_is_loading() && (library_maker_get_new_count() > 0 || library_index_count() == 0);
    if (shows) {
        // This is asked many times per frame
        static char text[32];
        static int count = -1;
        if (count != found_count) {
            count = found_count;
            snprintf(text, sizeof(text), "%d %s so far", count, count == 1 ? "game" : "games");
        }
        strlcpy(out, text, size);
    }
    return shows;
}

bool library_check_take_result (char *out, size_t size) {
    snprintf(out, size, "%s", result);
    result[0] = '\0';
    return out[0];
}

bool library_check_is_missing (int game) {
    return states && (states[game] & STATE_MISSING);
}

bool library_check_is_gone (int game) {
    // It could have been moved to a folder that can't be read, or that was not searched yet.
    return library_check_is_missing(game) && check == CHECK_FINISHING && failed_count == 0;
}

void library_check_set_missing (const char *path) {
    int game = states ? library_index_find_new(path) : -1;
    if (game >= 0) {
        set_missing(game, true);
    }
}

void library_check_set_there (const char *path) {
    int game = states ? library_index_find_new(path) : -1;
    if (game >= 0) {
        set_missing(game, false);
    } else if (check != CHECK_STOPPED && (game_type_is_rom(path) || game_type_is_disk(path))) {
        start_again();
    }
}

bool library_check_has_left_out (void) {
    return leaves_out;
}

const char *library_check_why_empty (void) {
    if (library_index_count() > 0) {
        return NULL;
    }
    return library_index_does_not_fit() ? "The list of your games is too large without an Expansion Pak.\n\nDelete library.idx in the folder menu, and the menu makes a shorter one. Your games still start from Files."
        : leaves_out ? "There is not enough memory for the list of your games.\n\nTurn off the music or the background picture, then turn the N64 off and on."
        : check == CHECK_STOPPED || (check == CHECK_DONE && failed_count > 0) ? "The SD card couldn't be read.\n\nTurn the N64 off and on to look for your games again."
        : NULL;
}

int library_check_missing_count (void) {
    return missing_count;
}
