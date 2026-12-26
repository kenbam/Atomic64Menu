/**
 * @file playtime.c
 * @brief Playtime tracking
 * @ingroup menu
 */

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "../flashcart/flashcart.h"
#include "../utils/hash.h"
#include "playtime.h"
#include "utils/fs.h"
#include "utils/safe_file.h"

#define PLAYTIME_ENTRIES_MAX 4096

static char *playtime_path = NULL;

typedef enum {
    SC64_SETTING_ID_PLAYTIME_ACTIVE = 1,
    SC64_SETTING_ID_PLAYTIME_ROM_HASH = 2,
    SC64_SETTING_ID_PLAYTIME_SECONDS = 3,
} sc64_playtime_setting_id_t;

static uint32_t playtime_tracker_key_hash(const playtime_entry_t *entry, const char *path, const char *game_id) {
    if (game_id && game_id[0] != '\0') {
        return (uint32_t)fnv1a64_str(game_id);
    }
    if (entry && entry->game_id[0] != '\0') {
        return (uint32_t)fnv1a64_str(entry->game_id);
    }
    if (path && path[0] != '\0') {
        return (uint32_t)fnv1a64_str(path);
    }
    if (entry && entry->path) {
        return (uint32_t)fnv1a64_str(entry->path);
    }
    return 0;
}

static bool playtime_sc64_tracker_read(uint32_t *active, uint32_t *rom_hash, uint32_t *seconds) {
    if (!active || !rom_hash || !seconds) {
        return false;
    }
    if (flashcart_get_setting_u32(SC64_SETTING_ID_PLAYTIME_ACTIVE, active) != FLASHCART_OK) {
        return false;
    }
    if (flashcart_get_setting_u32(SC64_SETTING_ID_PLAYTIME_ROM_HASH, rom_hash) != FLASHCART_OK) {
        return false;
    }
    if (flashcart_get_setting_u32(SC64_SETTING_ID_PLAYTIME_SECONDS, seconds) != FLASHCART_OK) {
        return false;
    }
    return true;
}

/** Stop counting. The game and its seconds stay for the next start of the menu. */
static void playtime_sc64_tracker_keep(void) {
    flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_ACTIVE, 0);
}

static bool playtime_sc64_tracker_clear(void) {
    if (flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_SECONDS, 0) != FLASHCART_OK) {
        return false;
    }
    if (flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_ROM_HASH, 0) != FLASHCART_OK) {
        return false;
    }
    if (flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_ACTIVE, 0) != FLASHCART_OK) {
        return false;
    }
    return true;
}

static bool playtime_sc64_tracker_start(const char *path) {
    char game_id[ROM_STABLE_ID_LENGTH] = {0};
    rom_info_get_stable_id_for_path(path, game_id, sizeof(game_id));
    uint32_t rom_hash = playtime_tracker_key_hash(NULL, path, game_id);
    if (rom_hash == 0) {
        return false;
    }
    if (flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_SECONDS, 0) != FLASHCART_OK) {
        return false;
    }
    if (flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_ROM_HASH, rom_hash) != FLASHCART_OK) {
        return false;
    }
    if (flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_ACTIVE, 1) != FLASHCART_OK) {
        return false;
    }
    return true;
}

static void playtime_entry_free(playtime_entry_t *entry) {
    if (!entry) {
        return;
    }
    free(entry->path);
    entry->path = NULL;
}

bool playtime_set_path(playtime_entry_t *entry, const char *path) {
    char *dup = strdup(path);
    if (!dup) {
        return false;
    }
    free(entry->path);
    entry->path = dup;
    entry->path_hash = (uint32_t)fnv1a64_str(path);
    return true;
}

static playtime_entry_t *playtime_find_path(playtime_db_t *db, const char *path) {
    // A playlist looks up hundreds of paths that start the same.
    uint32_t hash = (uint32_t)fnv1a64_str(path);
    for (uint32_t i = 0; i < db->count; i++) {
        if (db->entries[i].path_hash == hash && db->entries[i].path && strcmp(db->entries[i].path, path) == 0) {
            return &db->entries[i];
        }
    }
    return NULL;
}

static void playtime_entry_set_identity(playtime_entry_t *entry, const char *path, const char *game_id) {
    if (!entry) {
        return;
    }

    if (path && path[0] != '\0' && (!entry->path || strcmp(entry->path, path) != 0)) {
        playtime_set_path(entry, path);
    }

    if (game_id && game_id[0] != '\0') {
        snprintf(entry->game_id, sizeof(entry->game_id), "%s", game_id);
    }
}

void playtime_init (char *path) {
    char *dup = path ? strdup(path) : NULL;
    if (dup || !path) {
        free(playtime_path);
        playtime_path = dup;
    }
}

void playtime_free (playtime_db_t *db) {
    if (!db || !db->entries) {
        return;
    }
    for (uint32_t i = 0; i < db->count; i++) {
        playtime_entry_free(&db->entries[i]);
    }
    free(db->entries);
    db->entries = NULL;
    db->count = 0;
}

static bool playtime_grow(playtime_db_t *db, uint32_t count) {
    if (count <= db->count) {
        return true;
    }
    if (count > PLAYTIME_ENTRIES_MAX) {
        return false;
    }
    playtime_entry_t *new_entries = realloc(db->entries, count * sizeof(playtime_entry_t));
    if (!new_entries) {
        return false;
    }
    memset(&new_entries[db->count], 0, (count - db->count) * sizeof(playtime_entry_t));
    db->entries = new_entries;
    db->count = count;
    return true;
}

static playtime_entry_t *playtime_add_entry(playtime_db_t *db, const char *path, const char *game_id) {
    if (!playtime_grow(db, db->count + 1)) {
        return NULL;
    }
    playtime_entry_t *entry = &db->entries[db->count - 1];
    playtime_entry_set_identity(entry, path, game_id);
    if (!entry->path) {
        db->count--;
        return NULL;
    }
    return entry;
}

static void playtime_push_recent_session(playtime_entry_t *entry, uint64_t duration_seconds, int64_t ended_at) {
    if (!entry || duration_seconds == 0 || ended_at <= 0) {
        return;
    }

    for (int i = PLAYTIME_RECENT_SESSIONS_MAX - 1; i > 0; i--) {
        entry->recent_sessions[i] = entry->recent_sessions[i - 1];
    }

    entry->recent_sessions[0].duration_seconds = duration_seconds;
    entry->recent_sessions[0].ended_at = ended_at;

    if (entry->recent_sessions_count < PLAYTIME_RECENT_SESSIONS_MAX) {
        entry->recent_sessions_count++;
    }
}

playtime_entry_t *playtime_get (playtime_db_t *db, const char *path) {
    if (!db || !path) {
        return NULL;
    }

    // Fast path: direct path match (no SD I/O).
    playtime_entry_t *entry = playtime_find_path(db, path);
    if (entry) {
        return entry;
    }

    // Slow path: compute stable ID and match by game identity.
    char game_id[ROM_STABLE_ID_LENGTH] = {0};
    if (rom_info_get_stable_id_for_path(path, game_id, sizeof(game_id))) {
        for (uint32_t i = 0; i < db->count; i++) {
            if (db->entries[i].game_id[0] != '\0' && strcmp(db->entries[i].game_id, game_id) == 0) {
                return &db->entries[i];
            }
        }
    }
    return NULL;
}

playtime_entry_t *playtime_get_if_cached (playtime_db_t *db, const char *path) {
    if (!db || !path) {
        return NULL;
    }

    // Fast path: direct path match (no SD I/O).
    playtime_entry_t *entry = playtime_find_path(db, path);
    if (entry) {
        return entry;
    }

    // Fallback: stable ID match using only the in-memory cache.
    char game_id[ROM_STABLE_ID_LENGTH] = {0};
    if (rom_info_get_stable_id_for_path_cached(path, game_id, sizeof(game_id))) {
        for (uint32_t i = 0; i < db->count; i++) {
            if (db->entries[i].game_id[0] != '\0' && strcmp(db->entries[i].game_id, game_id) == 0) {
                return &db->entries[i];
            }
        }
    }

    return NULL;
}

static uint64_t parse_seconds(const char *value) {
    long long seconds = strtoll(value, NULL, 10);
    return seconds > 0 ? (uint64_t)seconds : 0;
}

/** The file could not be read completely, so it must not be replaced with what was. */
static bool load_failed = false;
static bool tracker_is_counted = false;     // Its seconds are in the list, but the list is not on the card yet

bool playtime_is_unreadable (void) {
    return load_failed;
}

// The file is read line by line because mini.c searches all earlier keys for every key it adds.
static void playtime_parse_line(playtime_db_t *db, char *line) {
    line[strcspn(line, "\r\n")] = '\0';

    char *field;
    unsigned long index = strtoul(line, &field, 10);
    if (field == line || *field != '_' || index >= PLAYTIME_ENTRIES_MAX) {
        return;
    }
    field++;
    char *value = strchr(field, '=');
    if (!value) {
        return;
    }
    if (!playtime_grow(db, index + 1)) {
        load_failed = true;
        return;
    }
    *value++ = '\0';

    playtime_entry_t *entry = &db->entries[index];
    unsigned int session;
    char session_field[16];
    if (strcmp(field, "path") == 0) {
        playtime_entry_set_identity(entry, value, NULL);
    } else if (strcmp(field, "game_id") == 0) {
        playtime_entry_set_identity(entry, NULL, value);
    } else if (strcmp(field, "total") == 0) {
        entry->total_seconds = parse_seconds(value);
    } else if (strcmp(field, "last_session") == 0) {
        entry->last_session_seconds = parse_seconds(value);
    } else if (strcmp(field, "last_played") == 0) {
        entry->last_played = strtoll(value, NULL, 10);
    } else if (strcmp(field, "active_start") == 0) {
        entry->active_start = strtoll(value, NULL, 10);
    } else if (strcmp(field, "active") == 0) {
        entry->active = strtol(value, NULL, 10) != 0;
    } else if (strcmp(field, "play_count") == 0) {
        entry->play_count = strtoul(value, NULL, 10);
    } else if (strcmp(field, "recent_count") == 0) {
        unsigned long recent_count = parse_seconds(value);
        entry->recent_sessions_count = recent_count < PLAYTIME_RECENT_SESSIONS_MAX ? recent_count : PLAYTIME_RECENT_SESSIONS_MAX;
    } else if (sscanf(field, "recent_%u_%15s", &session, session_field) == 2 && session < PLAYTIME_RECENT_SESSIONS_MAX) {
        if (strcmp(session_field, "duration") == 0) {
            entry->recent_sessions[session].duration_seconds = parse_seconds(value);
        } else if (strcmp(session_field, "ended_at") == 0) {
            entry->recent_sessions[session].ended_at = strtoll(value, NULL, 10);
        }
    }
}

void playtime_load (playtime_db_t *db) {
    if (!db || !playtime_path) {
        return;
    }

    playtime_free(db);

    safe_file_recover(playtime_path);
    FILE *f = fopen(playtime_path, "rb");
    load_failed = !f && !file_is_missing(playtime_path);
    tracker_is_counted = false;
    if (!f) {
        playtime_save(db);
        return;
    }
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        playtime_parse_line(db, line);
    }
    load_failed |= ferror(f) != 0;
    fclose(f);

    bool migrated = false;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < db->count; i++) {
        playtime_entry_t *entry = &db->entries[i];
        if (!entry->path) {
            continue;
        }
        if (entry->game_id[0] == '\0' && rom_info_get_stable_id_for_path(entry->path, entry->game_id, sizeof(entry->game_id))) {
            migrated = true;
        }
        db->entries[kept++] = *entry;
    }
    db->count = kept;

    if (migrated) {
        playtime_save(db);
    }
}

bool playtime_save (playtime_db_t *db) {
    if (!db || !playtime_path || load_failed) {
        return false;
    }

    db->dirty = true;
    FILE *f = safe_file_open(playtime_path);
    if (!f) {
        return false;
    }

    fprintf(f, "[stats]\ncount=%" PRIu32 "\n", db->count);
    for (uint32_t i = 0; i < db->count; i++) {
        unsigned int n = i;
        playtime_entry_t *entry = &db->entries[i];
        fprintf(f, "%u_path=%s\n", n, entry->path ? entry->path : "");
        fprintf(f, "%u_game_id=%s\n", n, entry->game_id);
        fprintf(f, "%u_total=%" PRIu64 "\n", n, entry->total_seconds);
        fprintf(f, "%u_last_session=%" PRIu64 "\n", n, entry->last_session_seconds);
        fprintf(f, "%u_last_played=%" PRId64 "\n", n, entry->last_played);
        fprintf(f, "%u_active_start=%" PRId64 "\n", n, entry->active_start);
        fprintf(f, "%u_active=%d\n", n, entry->active ? 1 : 0);
        fprintf(f, "%u_play_count=%" PRIu32 "\n", n, entry->play_count);
        fprintf(f, "%u_recent_count=%" PRIu32 "\n", n, entry->recent_sessions_count);
        for (uint32_t j = 0; j < entry->recent_sessions_count; j++) {
            fprintf(f, "%u_recent_%u_duration=%" PRIu64 "\n", n, (unsigned int)j, entry->recent_sessions[j].duration_seconds);
            fprintf(f, "%u_recent_%u_ended_at=%" PRId64 "\n", n, (unsigned int)j, entry->recent_sessions[j].ended_at);
        }
    }

    if (!safe_file_commit(f, playtime_path)) {
        return false;
    }
    db->dirty = false;
    if (tracker_is_counted) {
        tracker_is_counted = false;
        playtime_sc64_tracker_clear();
    }
    return true;
}

void playtime_save_if_dirty (playtime_db_t *db) {
    if (db && db->dirty) {
        playtime_save(db);
    }
}

bool playtime_finalize_active (playtime_db_t *db, time_t now, uint32_t *session) {
    *session = 0;
    if (!db || now < 0) {
        return false;
    }

    bool changed = false;

    uint32_t active = 0;
    uint32_t rom_hash = 0;
    uint32_t seconds = 0;
    bool sc64_tracker_available = playtime_sc64_tracker_read(&active, &rom_hash, &seconds);
    bool played = sc64_tracker_available && active != 0 && rom_hash != 0;
    if (sc64_tracker_available) {
        // Not active: an earlier start could not save it, see playtime_sc64_tracker_keep.
        if ((rom_hash != 0) && (seconds > 0)) {
            for (uint32_t i = 0; i < db->count; i++) {
                playtime_entry_t *entry = &db->entries[i];
                if (!entry->path) {
                    continue;
                }
                if (playtime_tracker_key_hash(entry, NULL, NULL) != rom_hash) {
                    continue;
                }
                entry->total_seconds += (uint64_t)seconds;
                entry->last_session_seconds = (uint64_t)seconds;
                *session = active ? seconds : 0;     // What to say about the game that just ended
                entry->last_played = (int64_t)now;
                playtime_push_recent_session(entry, (uint64_t)seconds, (int64_t)now);
                changed = true;
                break;
            }
        }
    }

    for (uint32_t i = 0; i < db->count; i++) {
        playtime_entry_t *entry = &db->entries[i];
        if (!entry->active) {
            continue;
        }

        if (sc64_tracker_available) {
            // SC64 firmware tracker is authoritative; clear legacy marker to avoid double-counting.
            changed = true;
        } else {
            if (entry->active_start > 0 && now >= entry->active_start) {
                uint64_t delta = (uint64_t)(now - entry->active_start);
                entry->total_seconds += delta;
                entry->last_session_seconds = delta;
                *session = delta;
                playtime_push_recent_session(entry, delta, (int64_t)now);
                changed = true;
            }
        }

        entry->active = false;
        entry->active_start = 0;
        played = true;
    }

    // Keep the time in the flashcart until it is on the card. A list that can't be read may have the game.
    bool saved = !load_failed && (!changed || playtime_save(db));
    if (sc64_tracker_available && saved) {
        playtime_sc64_tracker_clear();
    } else if (sc64_tracker_available) {
        // It would count the time in the menu.
        playtime_sc64_tracker_keep();
        tracker_is_counted = !load_failed;
    }
    return played;
}

static playtime_entry_t *playtime_get_or_add(playtime_db_t *db, const char *path) {
    char game_id[ROM_STABLE_ID_LENGTH] = {0};
    rom_info_get_stable_id_for_path(path, game_id, sizeof(game_id));

    playtime_entry_t *entry = playtime_get(db, path);
    if (!entry) {
        entry = playtime_add_entry(db, path, game_id);
    } else {
        playtime_entry_set_identity(entry, path, game_id);
    }
    return entry;
}

void playtime_mark_played (playtime_db_t *db, const char *path, time_t now) {
    if (!db || !path || now < 0) {
        return;
    }

    playtime_entry_t *entry = playtime_get_or_add(db, path);
    if (entry) {
        entry->last_played = (int64_t)now;
        db->dirty = true;
    }
}

void playtime_start_session (playtime_db_t *db, const char *path, time_t now) {
    if (!db || !path || now < 0) {
        return;
    }
    if (load_failed) {
        // This session can't be saved, and starting the tracker would lose the time of the last game.
        return;
    }

    playtime_entry_t *entry = playtime_get_or_add(db, path);
    if (!entry) {
        return;
    }

    entry->last_played = (int64_t)now;
    tracker_is_counted = false;
    if (playtime_sc64_tracker_start(path)) {
        entry->active = false;
        entry->active_start = 0;
    } else {
        entry->active = true;
        entry->active_start = (int64_t)now;
    }
    entry->play_count++;

    playtime_save(db);
}
