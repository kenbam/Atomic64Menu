/**
 * @file players.c
 * @brief The people who play on this console, each with their own saves
 * @ingroup menu
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <libdragon.h>

#include "menu_paths.h"
#include "players.h"
#include "utils/fs.h"
#include "utils/ini_file.h"

// Everything in this folder has a name of 16 to 30 letters. On exFAT these never cross a sector, so a power cut can't leave half a
// name, which would make the folder unreadable. See save_history.c.
#define LIST_FILE       MENU_DIR_PLAYERS "/list of players.ini"
#define COPY_FILE       MENU_DIR_PLAYERS "/copy of players.ini"
#define FIRST_NAME      "Player 1"
#define GROUP           "players"

#define FOLDER_MIDDLE   " - player "
#define CODE_LENGTH     (5)
#define FOLDER_END      (sizeof(FOLDER_MIDDLE) - 1 + CODE_LENGTH)
#define FOLDER_TRIES    (20)

typedef struct {
    player_t players[PLAYERS_MAX];
    int count;
    int current;
    bool asks;
} list_t;

static char prefix[32];
static list_t list;
static players_state_t state = PLAYERS_UNREADABLE;
static bool unsure = false;     // Writing who plays failed, and the card may have it all the same

static void get_path (const char *file, char *out, size_t size) {
    snprintf(out, size, "%s%s", prefix, file);
}

static void get_folder_path (const char *folder, char *out, size_t size) {
    snprintf(out, size, "%s" MENU_DIR_PLAYERS "/%s", prefix, folder);
}

static bool is_folder (const char *folder) {
    size_t length = strlen(folder);
    if (length <= FOLDER_END || length >= PLAYER_FOLDER_LENGTH || strncmp(folder + length - FOLDER_END, FOLDER_MIDDLE, sizeof(FOLDER_MIDDLE) - 1) != 0) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        bool in_code = i >= length - CODE_LENGTH;
        if (!isalnum((unsigned char)folder[i]) && (in_code || (folder[i] != ' ' && folder[i] != '-'))) {
            return false;
        }
    }
    return true;
}

static void clean_name (const char *name, char out[PLAYER_NAME_LENGTH]) {
    name += strspn(name, " ");
    snprintf(out, PLAYER_NAME_LENGTH, "%s", name);
    size_t length = strlen(out);
    // Not half of a letter
    while (length > 0 && (name[length] & 0xC0) == 0x80) {
        out[--length] = '\0';
    }
    while (length > 0 && (out[length - 1] == ' ' || iscntrl((unsigned char)out[length - 1]))) {
        out[--length] = '\0';
    }
}

static int find_folder (const list_t *in, const char *folder) {
    for (int i = 0; i < in->count; i++) {
        if (strcasecmp(in->players[i].folder, folder) == 0) {
            return i;
        }
    }
    return -1;
}

static bool has_name (const list_t *in, const char *name) {
    for (int i = 0; i < in->count; i++) {
        if (strcasecmp(in->players[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/** Nobody could tell two with the same name apart, and would play with the wrong saves. */
static void number_name (const list_t *others, player_t *player) {
    char name[PLAYER_NAME_LENGTH];
    snprintf(name, sizeof(name), "%s", player->name);
    int length = strlen(name);
    // Room for the number, and not half of a letter
    while (length > 0 && (length > PLAYER_NAME_TYPED - 2 || (name[length] & 0xC0) == 0x80 || name[length - 1] == ' ')) {
        length--;
    }
    for (int number = 2; has_name(others, player->name); number++) {
        snprintf(player->name, sizeof(player->name), "%.*s %d", length, name, number);
    }
}

static void set_first_player (list_t *out) {
    *out = (list_t) { .count = 1, .asks = true };
    snprintf(out->players[0].name, PLAYER_NAME_LENGTH, FIRST_NAME);
}

static int free_color (const list_t *in) {
    for (int color = 0; color < PLAYER_COLORS; color++) {
        bool used = false;
        for (int i = 0; i < in->count; i++) {
            used |= in->players[i].color == color;
        }
        if (!used) {
            return color;
        }
    }
    return 0;
}

/** Returns false if the file is missing, damaged or can't be read. Then nobody may guess who plays. */
static bool read_list (const char *file, list_t *out) {
    char path[128];
    get_path(file, path, sizeof(path));
    mini_t *ini = ini_load(path);
    if (!ini) {
        return false;
    }
    *out = (list_t) { .count = mini_get_int(ini, GROUP, "count", 0), .asks = mini_get_bool(ini, GROUP, "ask", true) };
    bool ok = out->count >= 1 && out->count <= PLAYERS_MAX && mini_value_exists(ini, GROUP, "current") == MINI_OK;
    int count = ok ? out->count : 0;
    out->count = 0;
    for (int i = 0; ok && i < count; i++) {
        char group[12];
        snprintf(group, sizeof(group), "%d", i + 1);
        player_t *player = &out->players[i];
        clean_name(mini_get_string(ini, group, "name", ""), player->name);
        const char *folder = mini_get_string(ini, group, "folder", "");
        ok = player->name[0] && (i == 0 ? !folder[0] : is_folder(folder) && find_folder(out, folder) < 0);
        snprintf(player->folder, sizeof(player->folder), "%s", folder);
        player->color = mini_get_int(ini, group, "color", 0);
        if (player->color < 0 || player->color >= PLAYER_COLORS) {
            player->color = 0;
        }
        out->count = i + 1;
    }
    if (ok) {
        out->current = find_folder(out, mini_get_string(ini, GROUP, "current", ""));
        ok = out->current >= 0;
    }
    mini_free(ini);
    return ok;
}

static bool write_list (const char *file, const list_t *in) {
    char path[128];
    get_path(file, path, sizeof(path));
    mini_t *ini = mini_create(path);
    if (!ini) {
        return false;
    }
    mini_set_int(ini, GROUP, "count", in->count);
    mini_set_string(ini, GROUP, "current", in->players[in->current].folder);
    mini_set_bool(ini, GROUP, "ask", in->asks);
    for (int i = 0; i < in->count; i++) {
        char group[12];
        snprintf(group, sizeof(group), "%d", i + 1);
        mini_set_string(ini, group, "name", in->players[i].name);
        mini_set_int(ini, group, "color", in->players[i].color);
        if (i > 0) {
            mini_set_string(ini, group, "folder", in->players[i].folder);
        }
    }
    bool ok = ini_save(ini);
    mini_free(ini);
    return ok;
}


static bool change (const list_t *next, bool with_copy) {
    if (state == PLAYERS_UNREADABLE) {
        return false;
    }
    char path[128];
    get_path(MENU_DIR_PLAYERS, path, sizeof(path));
    if (directory_create(path) || !write_list(LIST_FILE, next)) {
        unsure = unsure || next->current != list.current;
        return false;
    }
    unsure = false;
    list = *next;
    // The copy only has to know who there is, so it isn't written each time somebody else plays.
    if (with_copy || state != PLAYERS_OK) {
        write_list(COPY_FILE, &list);
    }
    state = PLAYERS_OK;
    return true;
}

typedef struct {
    player_t *found;
    int count, max;
    const list_t *known;
} folder_search_t;

static void add_folder (void *arg, const char *name, int64_t size, bool is_directory) {
    folder_search_t *search = arg;
    if (!is_directory || !is_folder(name) || find_folder(search->known, name) >= 0 || search->count == search->max) {
        return;
    }
    player_t *player = &search->found[search->count++];
    *player = (player_t) { 0 };
    snprintf(player->folder, sizeof(player->folder), "%s", name);
    snprintf(player->name, sizeof(player->name), "%.*s", (int)(strlen(name) - FOLDER_END), name);
}

/** Somebody played with this folder. One that is empty comes from a power cut before its player was in the list. */
static bool is_used (const player_t *player) {
    char path[128];
    size_t length;
    get_folder_path(player->folder, path, sizeof(path));
    length = strlen(path);
    snprintf(path + length, sizeof(path) - length, "/history.ini");
    return !file_is_missing(path);
}

/** Returns PLAYERS_OK if there are no other players. */
static players_state_t read_folders (list_t *out) {
    char path[128];
    player_t found[2 * PLAYERS_MAX];
    set_first_player(out);
    folder_search_t search = { .found = found, .max = 2 * PLAYERS_MAX, .known = out };
    get_path(MENU_DIR_PLAYERS, path, sizeof(path));
    if (directory_read(path, add_folder, &search) == DIRECTORY_ERROR) {
        return PLAYERS_UNREADABLE;
    }
    for (int i = 0; i < search.count && out->count < PLAYERS_MAX; i++) {
        if (is_used(&found[i])) {
            found[i].color = free_color(out);
            number_name(out, &found[i]);
            out->players[out->count++] = found[i];
        }
    }
    return out->count > 1 ? PLAYERS_FROM_FOLDERS : PLAYERS_OK;
}

void players_init (const char *storage_prefix) {
    snprintf(prefix, sizeof(prefix), "%s", storage_prefix);
    unsure = false;
    // Reading can fail once and work the next time.
    if (read_list(LIST_FILE, &list) || read_list(LIST_FILE, &list)) {
        state = PLAYERS_OK;
        return;
    }
    char path[128];
    get_path(LIST_FILE, path, sizeof(path));
    bool missing = file_is_missing(path);
    if (read_list(COPY_FILE, &list)) {
        list.current = 0;
        state = missing && list.count == 1 ? PLAYERS_OK : PLAYERS_FROM_COPY;
        return;
    }
    state = read_folders(&list);
    if (state == PLAYERS_OK && !missing) {
        // There is a list, and nobody knows what was in it.
        state = PLAYERS_FROM_FOLDERS;
    }
}

players_state_t players_get_state (void) {
    return state;
}

int players_count (void) {
    return list.count;
}

const player_t *players_get (int player) {
    return &list.players[player];
}

int players_current (void) {
    return list.current;
}

int players_next_color (void) {
    return free_color(&list);
}

bool players_first_is_unnamed (void) {
    return strcmp(list.players[0].name, FIRST_NAME) == 0;
}

const char *players_shown_name (void) {
    return list.count > 1 ? list.players[list.current].name : NULL;
}

bool players_asks (void) {
    return list.asks;
}

bool players_select (int player) {
    list_t next = list;
    next.current = player;
    return change(&next, false);
}

bool players_set_asks (bool asks) {
    list_t next = list;
    next.asks = asks;
    return change(&next, false);
}

bool players_rename (int player, const char *name) {
    list_t next = list;
    clean_name(name, next.players[player].name);
    return next.players[player].name[0] && change(&next, true);
}

bool players_set_color (int player, int color) {
    list_t next = list;
    next.players[player].color = color;
    return change(&next, true);
}

static bool make_folder_name (const char *name, char out[PLAYER_FOLDER_LENGTH]) {
    char letters[PLAYER_NAME_TYPED + 1];
    size_t length = 0;
    for (; *name && length < PLAYER_NAME_TYPED; name++) {
        if (isalnum((unsigned char)*name) || (*name == ' ' && length > 0)) {
            letters[length++] = *name;
        }
    }
    while (length > 0 && letters[length - 1] == ' ') {
        length--;
    }
    letters[length] = '\0';

    uint32_t random;
    if (getentropy(&random, sizeof(random)) != 0) {
        return false;
    }
    char code[CODE_LENGTH + 1] = "";
    for (int i = 0; i < CODE_LENGTH; i++, random /= 36) {
        code[i] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[random % 36];
    }
    snprintf(out, PLAYER_FOLDER_LENGTH, "%s" FOLDER_MIDDLE "%s", length > 0 ? letters : "Somebody", code);
    return true;
}

bool players_add (const char *name, const char *first_name) {
    list_t next = list;
    if (next.count == PLAYERS_MAX || state == PLAYERS_UNREADABLE) {
        return false;
    }
    player_t *player = &next.players[next.count];
    *player = (player_t) { .color = free_color(&list) };
    clean_name(name, player->name);
    if (first_name) {
        clean_name(first_name, next.players[0].name);
    }
    if (!player->name[0] || !next.players[0].name[0]) {
        return false;
    }
    char path[128];
    for (int i = 0; i < FOLDER_TRIES; i++) {
        if (!make_folder_name(player->name, player->folder)) {
            return false;
        }
        get_folder_path(player->folder, path, sizeof(path));
        // Only the folder keeps the name from being used again.
        if (find_folder(&list, player->folder) < 0 && file_is_missing(path)) {
            next.count++;
            return !directory_create(path) && !file_is_missing(path) && change(&next, true);
        }
    }
    return false;
}

bool players_bring_back (const player_t *player) {
    list_t next = list;
    if (next.count == PLAYERS_MAX || find_folder(&list, player->folder) >= 0) {
        return false;
    }
    next.players[next.count] = *player;
    next.players[next.count].color = free_color(&list);
    number_name(&list, &next.players[next.count++]);
    return change(&next, true);
}

bool players_remove (int player) {
    list_t next = list;
    if (player <= 0 || player >= next.count || player == next.current) {
        return false;
    }
    memmove(&next.players[player], &next.players[player + 1], (next.count - player - 1) * sizeof(player_t));
    next.count--;
    next.current -= next.current > player;
    return change(&next, true);
}

int players_find_removed (player_t *found, int max) {
    char path[128];
    folder_search_t search = { .found = found, .max = max, .known = &list };
    get_path(MENU_DIR_PLAYERS, path, sizeof(path));
    directory_read(path, add_folder, &search);
    return search.count;
}

bool players_is_settled (void) {
    if (state != PLAYERS_OK || !unsure || change(&list, true)) {
        return state == PLAYERS_OK;
    }
    list_t on_card;
    unsure = !read_list(LIST_FILE, &on_card) || strcmp(on_card.players[on_card.current].folder, list.players[list.current].folder) != 0;
    return !unsure;
}

void players_get_path_of (int player, const char *name, char *out, size_t size) {
    const char *folder = list.players[player].folder;
    snprintf(out, size, "%s%s%s/%s", prefix, folder[0] ? MENU_DIR_PLAYERS "/" : MENU_DIR, folder, name);
}

void players_get_path (const char *name, char *out, size_t size) {
    players_get_path_of(list.current, name, out, size);
}

bool players_create_folder (int player) {
    char path[128];
    get_folder_path(list.players[player].folder, path, sizeof(path));
    return player == 0 || !directory_create(path);
}
