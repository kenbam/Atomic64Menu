/**
 * @file playtime_waiting.c
 * @brief The time of games that could not be saved when they were started, in one file for all players
 * @ingroup menu
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "playtime_waiting.h"
#include "utils/fs.h"
#include "utils/safe_file.h"
#include "utils/text_scan.h"

#define SESSIONS_MAX    (128)

static char *file_path = NULL;
static playtime_waiting_t sessions[SESSIONS_MAX];
static int count = 0;

void playtime_waiting_init (const char *path) {
    free(file_path);
    file_path = path ? strdup(path) : NULL;
}

/** The file is read each time, because it is nearly always missing. */
static bool load (void) {
    count = 0;
    if (!file_path) {
        return false;
    }
    file_state_t state = safe_file_check(file_path, NULL, NULL);
    if (state == FILE_MISSING) {
        return true;
    }
    FILE *f = state == FILE_ERROR ? NULL : fopen(file_path, "rb");
    if (!f) {
        return false;
    }
    char line[80];
    while (count < SESSIONS_MAX && fgets(line, sizeof(line), f)) {
        playtime_waiting_t *session = &sessions[count];
        if (text_scan(line, "%" SCNx32 " %" SCNu32 " %" SCNd64, &session->rom_hash, &session->seconds, &session->ended_at) == 3
            && session->rom_hash != 0) {
            count++;
        }
    }
    bool ok = !ferror(f);
    fclose(f);
    return ok;
}

static bool save (void) {
    FILE *f = safe_file_open(file_path);
    if (!f) {
        return false;
    }
    fprintf(f, "game seconds ended_at\n");
    for (int i = 0; i < count; i++) {
        fprintf(f, "%08" PRIx32 " %" PRIu32 " %" PRId64 "\n", sessions[i].rom_hash, sessions[i].seconds, sessions[i].ended_at);
    }
    return safe_file_commit(f, file_path);
}

static int find (const playtime_waiting_t *session) {
    for (int i = 0; i < count; i++) {
        if (sessions[i].rom_hash == session->rom_hash && sessions[i].seconds == session->seconds && sessions[i].ended_at == session->ended_at) {
            return i;
        }
    }
    return -1;
}

bool playtime_waiting_add (uint32_t rom_hash, uint32_t seconds, int64_t ended_at) {
    if (!load() || count == SESSIONS_MAX) {
        return false;
    }
    playtime_waiting_t session = { .rom_hash = rom_hash, .seconds = seconds, .ended_at = ended_at };
    while (find(&session) >= 0) {
        session.ended_at++;     // Without a clock, all sessions can end at the same time
    }
    sessions[count++] = session;
    return save();
}

bool playtime_waiting_look_for (uint32_t rom_hash, uint32_t seconds, bool *found) {
    *found = false;
    if (!load()) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        *found |= sessions[i].rom_hash == rom_hash && sessions[i].seconds == seconds;
    }
    return true;
}

bool playtime_waiting_find (uint32_t rom_hash, playtime_waiting_t *session) {
    if (!load()) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        if (sessions[i].rom_hash == rom_hash) {
            *session = sessions[i];
            return true;
        }
    }
    return false;
}

bool playtime_waiting_remove (const playtime_waiting_t *session) {
    if (!load()) {
        return false;
    }
    int found = find(session);
    if (found < 0) {
        return true;
    }
    count--;
    memmove(&sessions[found], &sessions[found + 1], (count - found) * sizeof(sessions[0]));
    return save();
}
