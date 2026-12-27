/**
 * @file playtime.c
 * @brief Playtime tracking
 * @ingroup menu
 */

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "../flashcart/flashcart.h"
#include "../utils/hash.h"
#include "playtime.h"
#include "playtime_months.h"
#include "save_retry.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/safe_file.h"

#define PLAYTIME_ENTRIES_MAX 4096
#define NEW_SESSIONS_MAX 64
#define CLOCK_SLACK (60 * 60)
#define LONGEST_GUESS (4 * 60 * 60)
#define MONTHS_WAIT_US (1000000)

static char *playtime_path = NULL;
static char *months_path = NULL;
static save_retry_t months_retry;
static bool months_are_due = false;
static uint64_t busy_at_us;         // 0 until the menu runs with this list
static uint64_t recent_max = LONGEST_GUESS;

typedef enum {
    SC64_SETTING_ID_PLAYTIME_ACTIVE = 1,
    SC64_SETTING_ID_PLAYTIME_ROM_HASH = 2,
    SC64_SETTING_ID_PLAYTIME_SECONDS = 3,
} sc64_playtime_setting_id_t;

static uint32_t player_hash = 0;

void playtime_set_player(const char *folder) {
    player_hash = folder[0] ? (uint32_t)fnv1a64_str(folder) : 0;
}

static uint32_t playtime_game_hash(const playtime_entry_t *entry, const char *path, const char *game_id) {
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

/** Two players can have the same game, so the hash is a different one for each of them. */
static uint32_t playtime_tracker_key_hash(const playtime_entry_t *entry, const char *path, const char *game_id) {
    uint32_t hash = playtime_game_hash(entry, path, game_id);
    return hash == 0 || hash == player_hash ? hash : hash ^ player_hash;
}

/** Stop counting and read the time. The game and its seconds stay in the flashcart. */
static bool playtime_sc64_tracker_stop(uint32_t *active, uint32_t *rom_hash, uint32_t *seconds) {
    if (flashcart_get_setting_u32(SC64_SETTING_ID_PLAYTIME_ACTIVE, active) != FLASHCART_OK) {
        return false;
    }
    if (*active != 0 && flashcart_set_setting_u32(SC64_SETTING_ID_PLAYTIME_ACTIVE, 0) != FLASHCART_OK) {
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

bool playtime_is_counted_by_flashcart (void) {
    uint32_t seconds;
    return flashcart_get_setting_u32(SC64_SETTING_ID_PLAYTIME_SECONDS, &seconds) == FLASHCART_OK;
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
    // Without memory for it nothing is written, because the last path can belong to another player.
    free(playtime_path);
    playtime_path = path ? strdup(path) : NULL;
    free(months_path);
    months_path = NULL;
    months_retry = (save_retry_t) { 0 };
    if (path) {
        const char *extension = strrchr(path, '.');
        size_t size = strlen(path) + sizeof("_months.txt");
        months_path = malloc(size);
        if (months_path) {
            snprintf(months_path, size, "%.*s_months.txt", (int)(extension ? extension - path : (int)strlen(path)), path);
        }
    }
}

void playtime_free (playtime_db_t *db) {
    if (!db) {
        return;
    }
    playtime_months_stop();
    for (uint32_t i = 0; i < db->session_count; i++) {
        free(db->sessions[i].game);
    }
    free(db->sessions);
    db->sessions = NULL;
    db->session_count = 0;
    for (uint32_t i = 0; i < db->count; i++) {
        playtime_entry_free(&db->entries[i]);
    }
    free(db->entries);
    db->entries = NULL;
    db->count = 0;
}

void playtime_remove (playtime_db_t *db, playtime_entry_t *entry) {
    playtime_entry_free(entry);
    db->count--;
    memmove(entry, entry + 1, (&db->entries[db->count] - entry) * sizeof(*entry));
    db->dirty = true;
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

static bool playtime_add_session(playtime_db_t *db, const char *game, int64_t started_at, uint32_t seconds, bool is_open) {
    uint32_t waiting = 0;
    for (uint32_t i = 0; i < db->session_count; i++) {
        waiting += !db->sessions[i].is_counted;
    }
    if (waiting >= NEW_SESSIONS_MAX) {
        return true;    // The file with the months could not be written for a long time
    }
    playtime_new_session_t *more = realloc(db->sessions, (db->session_count + 1) * sizeof(*more));
    if (!more) {
        return false;
    }
    db->sessions = more;
    char *copy = strdup(game);
    if (!copy) {
        return false;
    }
    db->sessions[db->session_count++] = (playtime_new_session_t) {
        .started_at = started_at, .seconds = seconds, .is_open = is_open, .game = copy,
    };
    return true;
}

static playtime_new_session_t *playtime_get_open_session(playtime_db_t *db) {
    for (uint32_t i = 0; i < db->session_count; i++) {
        if (db->sessions[i].is_open) {
            return &db->sessions[i];
        }
    }
    return NULL;
}

/** The open session gets its time. If the clock doesn't fit to that, nobody knows its month. */
static void playtime_end_session(playtime_db_t *db, uint32_t rom_hash, uint32_t seconds, time_t now) {
    playtime_new_session_t *session = playtime_get_open_session(db);
    if (!session) {
        return;
    }
    session->is_open = false;
    session->seconds = playtime_tracker_key_hash(NULL, NULL, session->game) == rom_hash ? seconds : 0;
    if ((int64_t)now + CLOCK_SLACK < session->started_at + session->seconds) {
        free(session->game);
        db->session_count--;
        memmove(session, session + 1, (&db->sessions[db->session_count] - session) * sizeof(*session));
    }
}

static void playtime_open_session(playtime_db_t *db, const playtime_entry_t *entry, time_t now) {
    playtime_end_session(db, 0, 0, now);
    if (!playtime_months_is_date(now)) {
        return;
    }
    int64_t started_at = now;
    for (int i = 0; i < (int)db->session_count; i++) {
        if (started_at == db->sessions[i].started_at) {
            started_at++;       // The time also tells them apart
            i = -1;
        }
    }
    playtime_add_session(db, entry->game_id[0] ? entry->game_id : entry->path, started_at, 0, true);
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
static save_retry_t retry;

// The session in the flashcart that is part of the list. It is saved with the list, so a save that breaks doesn't count it twice.
static uint32_t counted_hash = 0;
static uint32_t counted_seconds = 0;
static bool counted_is_unsaved = false;

bool playtime_is_unreadable (void) {
    return load_failed;
}

// The file is read line by line because mini.c searches all earlier keys for every key it adds.
static void playtime_parse_line(playtime_db_t *db, char *line) {
    line[strcspn(line, "\r\n")] = '\0';

    // Older versions of the menu skip these lines.
    if (strncmp(line, "tracker=", 8) == 0) {
        uint32_t rom_hash, seconds;
        if (sscanf(line + 8, "%" SCNx32 " %" SCNu32, &rom_hash, &seconds) == 2) {
            counted_hash = rom_hash;
            counted_seconds = seconds;
        }
        return;
    }
    if (strncmp(line, "session=", 8) == 0) {
        int64_t started_at;
        uint32_t seconds;
        int is_open, game = 0;
        if (sscanf(line + 8, "%" SCNd64 " %" SCNu32 " %d%n", &started_at, &seconds, &is_open, &game) == 3 && line[8 + game] == ' '
            && playtime_months_is_date(started_at)
            && !playtime_add_session(db, line + 9 + game, started_at, seconds, is_open != 0)) {
            load_failed = true;
        }
        return;
    }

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
    if (!db) {
        return;
    }

    playtime_free(db);
    db->dirty = false;
    if (!playtime_path) {
        return;
    }

    safe_file_recover(playtime_path);
    // In a damaged folder, fopen would stop the console.
    FILE *f = file_get_state(playtime_path, NULL) == FILE_ERROR ? NULL : fopen(playtime_path, "rb");
    load_failed = !f && !file_is_missing(playtime_path);
    counted_hash = counted_seconds = 0;
    counted_is_unsaved = false;
    months_are_due = true;
    busy_at_us = 0;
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

/** Not before playtime.ini was saved without them: until then, the other file has to name them. */
static void playtime_drop_counted_sessions(playtime_db_t *db) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < db->session_count; i++) {
        if (db->sessions[i].is_counted) {
            free(db->sessions[i].game);
        } else {
            db->sessions[kept++] = db->sessions[i];
        }
    }
    db->session_count = kept;
}

/** Before the sessions of the list change. */
static void playtime_stop_months(void) {
    months_are_due |= playtime_months_stop();
}

bool playtime_save (playtime_db_t *db) {
    if (!db || !playtime_path || load_failed) {
        return false;
    }
    playtime_stop_months();

    db->dirty = true;
    FILE *f = safe_file_open(playtime_path);
    if (!f) {
        save_retry_note(&retry, false);
        return false;
    }

    fprintf(f, "[stats]\ncount=%" PRIu32 "\n", db->count);
    if (counted_hash != 0) {
        fprintf(f, "tracker=%08" PRIx32 " %" PRIu32 "\n", counted_hash, counted_seconds);
    }
    for (uint32_t i = 0; i < db->session_count; i++) {
        const playtime_new_session_t *session = &db->sessions[i];
        if (session->is_counted) {
            continue;
        }
        fprintf(f, "session=%" PRId64 " %" PRIu32 " %d %s\n", session->started_at, session->seconds, session->is_open, session->game);
    }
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

    bool saved = safe_file_commit(f, playtime_path);
    save_retry_note(&retry, saved);
    if (saved) {
        playtime_drop_counted_sessions(db);
        db->dirty = false;
        counted_is_unsaved = false;
    }
    return saved;
}

/** playtime.ini keeps the sessions until this worked, so the player doesn't have to know if it fails. */
static months_step_t playtime_save_months(playtime_db_t *db, time_t now) {
    if (!months_path || load_failed || db->dirty) {
        playtime_stop_months();
        return MONTHS_FAILED;
    }
    months_step_t step = playtime_months_step(months_path, db, now, recent_max);
    months_are_due = step == MONTHS_GO_ON;
    if (step != MONTHS_GO_ON) {
        save_retry_note(&months_retry, step == MONTHS_DONE);
    }
    return step;
}

void playtime_poll (playtime_db_t *db, bool is_busy) {
    if (is_busy || busy_at_us == 0) {
        busy_at_us = get_ticks_us();
    }
    if (save_retry_is_due(&retry)) {
        playtime_save(db);
    } else if ((months_are_due || save_retry_is_due(&months_retry)) && get_ticks_us() - busy_at_us > MONTHS_WAIT_US) {
        playtime_save_months(db, time(NULL));
    }
}

bool playtime_take_failure (void) {
    return save_retry_take_failure(&retry);
}

void playtime_save_if_dirty (playtime_db_t *db) {
    if (db && db->dirty) {
        playtime_save(db);
    }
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

static uint32_t playtime_path_hash(const char *path) {
    char game_id[ROM_STABLE_ID_LENGTH] = {0};
    rom_info_get_stable_id_for_path(path, game_id, sizeof(game_id));
    return playtime_tracker_key_hash(NULL, path, game_id);
}

/** Add the session in the flashcart to its game. */
static void playtime_count_tracker(playtime_db_t *db, playtime_entry_t *entry, uint32_t rom_hash, uint32_t seconds, time_t now) {
    entry->total_seconds += seconds;
    entry->last_session_seconds = seconds;
    entry->last_played = (int64_t)now;
    if (entry->play_count == 0) {
        entry->play_count = 1;      // The save at the start of this session failed
    }
    playtime_push_recent_session(entry, seconds, (int64_t)now);
    counted_hash = rom_hash;
    counted_seconds = seconds;
    counted_is_unsaved = true;
    playtime_end_session(db, rom_hash, seconds, now);
}

bool playtime_has_uncounted_game (void) {
    uint32_t active, rom_hash, seconds;
    return playtime_sc64_tracker_stop(&active, &rom_hash, &seconds) && rom_hash != 0 && seconds > 0
        && (rom_hash != counted_hash || seconds != counted_seconds);
}

/** Without a flashcart that counts, the time goes on while the console is off. A reset ends it right away. */
static uint32_t playtime_get_sure_seconds(uint64_t seconds) {
    return seconds <= LONGEST_GUESS || (sys_reset_type() == RESET_WARM && seconds <= UINT32_MAX) ? seconds : 0;
}

bool playtime_finalize_active (playtime_db_t *db, const char *last_game, time_t now, uint32_t *session) {
    *session = 0;
    if (!db || now < 0) {
        return false;
    }

    bool changed = false;

    uint32_t active = 0;
    uint32_t rom_hash = 0;
    uint32_t seconds = 0;
    bool sc64_tracker_available = playtime_sc64_tracker_stop(&active, &rom_hash, &seconds);
    bool played = sc64_tracker_available && active != 0 && rom_hash != 0;
    recent_max = sc64_tracker_available ? UINT64_MAX : LONGEST_GUESS;
    // Not active: an earlier start did not finish with it.
    if (sc64_tracker_available && active == 0 && rom_hash != 0 && rom_hash == counted_hash && seconds == counted_seconds) {
        playtime_sc64_tracker_clear();
    } else if (sc64_tracker_available && rom_hash != 0 && seconds > 0) {
        playtime_entry_t *game = NULL;
        for (uint32_t i = 0; i < db->count && !game; i++) {
            if (db->entries[i].path && playtime_tracker_key_hash(&db->entries[i], NULL, NULL) == rom_hash) {
                game = &db->entries[i];
            }
        }
        if (!game && last_game && playtime_path_hash(last_game) == rom_hash) {
            game = playtime_get_or_add(db, last_game);
        }
        // A game that is not found stays in the flashcart until it is started again, or another one is.
        if (game) {
            playtime_count_tracker(db, game, rom_hash, seconds, now);
            *session = active ? seconds : 0;     // What to say about the game that just ended
            changed = true;
        }
    }
    const playtime_new_session_t *open = playtime_get_open_session(db);
    if (open && sc64_tracker_available && (seconds == 0 || playtime_tracker_key_hash(NULL, NULL, open->game) != rom_hash)) {
        playtime_end_session(db, 0, 0, now);
        changed = true;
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
                playtime_end_session(db, playtime_tracker_key_hash(entry, NULL, NULL), playtime_get_sure_seconds(delta), now);
                changed = true;
            }
        }

        entry->active = false;
        entry->active_start = 0;
        played = true;
    }

    // The flashcart keeps the time, and the next start clears it if it is on the card.
    if (changed && !load_failed && !playtime_save(db) && !playtime_save(db)) {
        save_retry_tell(&retry);
    }
    return played;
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

    uint32_t active, rom_hash, seconds;
    if (playtime_sc64_tracker_stop(&active, &rom_hash, &seconds) && rom_hash != 0 && seconds > 0
        && (rom_hash != counted_hash || seconds != counted_seconds) && playtime_path_hash(path) == rom_hash) {
        playtime_count_tracker(db, entry, rom_hash, seconds, now);
    }
    if (counted_is_unsaved && !playtime_save(db)) {
        // Only the flashcart has the time of the last game, so this session isn't counted. The menu told so when it started.
        return;
    }

    if (db->session_count >= NEW_SESSIONS_MAX / 2) {
        while (playtime_save_months(db, now) == MONTHS_GO_ON) {     // The player is always too fast for playtime_poll
            sound_poll_if_low();
        }
    }

    entry->last_played = (int64_t)now;
    counted_hash = counted_seconds = 0;
    if (playtime_sc64_tracker_start(path)) {
        entry->active = false;
        entry->active_start = 0;
    } else {
        entry->active = true;
        entry->active_start = (int64_t)now;
    }
    entry->play_count++;
    playtime_open_session(db, entry, now);

    playtime_save(db);
}
