/**
 * @file playtime_months.c
 * @brief Seconds and starts of each game in each month
 * @ingroup menu
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <libdragon.h>

#include "playtime_months.h"
#include "utils/safe_file.h"
#include "utils/date_text.h"
#include "utils/text_scan.h"

#define FIRST_DATE          (1767225600)    // 2026, when the menu began to count
#define BUFFER_SIZE         (8 * 1024)      // Of each file. One transfer fits into a frame.
#define STEP_US             (3000)
#define COUNTED             "counted="      // The first line, with the start of each session that playtime.ini may still list
#define DAY                 (24 * 60 * 60)

typedef struct {
    char month[8];
    uint32_t starts;
    uint64_t seconds;
    const char *game;
} part_t;

typedef struct {
    part_t *part;
    int count;
} parts_t;

/** The new file on its way. The parts use the names of the games in the list. */
static struct {
    enum { IDLE, OPEN, CREATE, COPY, SAVE } next;
    char *path;
    FILE *old;
    FILE *new;
    char counted[1024];         // The first line
    char line[1024];
    bool at_line_start;
    parts_t parts;
    uint32_t entry;             // Of the list, for the first file
} job;

bool playtime_months_is_date (int64_t time) {
    return time >= FIRST_DATE;
}

static bool add_part (parts_t *parts, const part_t *part) {
    for (int i = 0; i < parts->count; i++) {
        part_t *other = &parts->part[i];
        if (strcmp(other->month, part->month) == 0 && strcmp(other->game, part->game) == 0) {
            other->starts += part->starts;
            other->seconds += part->seconds;
            return true;
        }
    }
    part_t *more = realloc(parts->part, (parts->count + 1) * sizeof(part_t));
    if (!more) {
        return false;
    }
    parts->part = more;
    parts->part[parts->count++] = *part;
    return true;
}

static int days_in_month (const struct tm *tm) {
    static const uint8_t days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int year = tm->tm_year + 1900;
    bool is_leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return days[tm->tm_mon] + (tm->tm_mon == 1 && is_leap);
}

/** The start counts for the month it was in, the time for each month it went into. */
static bool add_session (parts_t *parts, const char *game, int64_t started_at, uint64_t seconds) {
    part_t part = { .starts = 1, .game = game };
    do {
        time_t start = started_at;
        struct tm *tm = localtime(&start);
        if (!tm || date_text(part.month, sizeof(part.month), "%Y-%m", tm) == 0) {
            return true;
        }
        uint64_t month_left = ((days_in_month(tm) - tm->tm_mday + 1) * DAY) - (((tm->tm_hour * 60) + tm->tm_min) * 60) - tm->tm_sec;
        part.seconds = seconds < month_left ? seconds : month_left;
        if (!add_part(parts, &part)) {
            return false;
        }
        part.starts = 0;
        started_at += part.seconds;
        seconds -= part.seconds;
    } while (seconds > 0);
    return true;
}

static void write_part (FILE *f, const part_t *part) {
    fprintf(f, "%s %" PRIu32 " %" PRIu64 " %s\n", part->month, part->starts, part->seconds, part->game);
}

/** The sessions of the list that are over with some time are also the newest recent ones of their game. */
static uint32_t count_listed (const playtime_db_t *db, const char *game) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < db->session_count; i++) {
        const playtime_new_session_t *session = &db->sessions[i];
        count += !session->is_open && session->seconds > 0 && strcmp(session->game, game) == 0;
    }
    return count;
}

/** Write the recent sessions of a game to the first file. */
static bool write_recent (const playtime_db_t *db, const playtime_entry_t *entry, int64_t now, uint64_t recent_max) {
    const char *game = entry->game_id[0] ? entry->game_id : entry->path;
    parts_t parts = { 0 };
    bool ok = true;
    for (uint32_t j = count_listed(db, game); j < entry->recent_sessions_count && ok; j++) {
        uint64_t seconds = entry->recent_sessions[j].duration_seconds;
        if (seconds > recent_max) {
            seconds = 0;
        }
        int64_t ended_at = entry->recent_sessions[j].ended_at;
        if (playtime_months_is_date(ended_at - (int64_t)seconds) && ended_at <= now) {
            ok = add_session(&parts, game, ended_at - seconds, seconds);
        }
    }
    for (int j = 0; j < parts.count && ok; j++) {
        write_part(job.new, &parts.part[j]);
    }
    free(parts.part);
    return ok;
}

/** Mark the sessions that the first line of the file names. */
static void mark_counted (playtime_db_t *db, const char *counted) {
    for (uint32_t i = 0; i < db->session_count; i++) {
        playtime_new_session_t *session = &db->sessions[i];
        char started_at[24];
        snprintf(started_at, sizeof(started_at), "%" PRId64 " ", session->started_at);
        session->is_counted |= !session->is_open && strstr(counted, started_at);
    }
}

static bool has_new_session (const playtime_db_t *db) {
    for (uint32_t i = 0; i < db->session_count; i++) {
        if (!db->sessions[i].is_open && !db->sessions[i].is_counted) {
            return true;
        }
    }
    return false;
}

/** Find the part for a line of the file, and add the line to it. Returns -1 if there is none. */
static int add_line (parts_t *parts, const char *line) {
    for (int i = 0; i < parts->count; i++) {
        part_t *part = &parts->part[i];
        if (strncmp(line, part->month, strlen(part->month)) != 0) {
            continue;
        }
        uint32_t starts;
        uint64_t seconds;
        int game = 0;               // Its id can start with a space
        if (text_scan(line, "%*s %" SCNu32 " %" SCNu64 "%n", &starts, &seconds, &game) != 2 || line[game++] != ' ') {
            return -1;
        }
        size_t length = strcspn(line + game, "\r\n");
        if (strlen(part->game) == length && memcmp(line + game, part->game, length) == 0) {
            part->starts += starts;
            part->seconds += seconds;
            return i;
        }
    }
    return -1;
}

/** Copy the line with its part added. */
static void copy_line (void) {
    bool is_line = job.at_line_start && strncmp(job.line, COUNTED, strlen(COUNTED)) != 0;
    int found = is_line ? add_line(&job.parts, job.line) : -1;
    if (found >= 0) {
        write_part(job.new, &job.parts.part[found]);
        job.parts.part[found] = job.parts.part[--job.parts.count];
    } else if (is_line || !job.at_line_start) {
        fputs(job.line, job.new);
    }
    job.at_line_start = strchr(job.line, '\n') != NULL;
}

/** The lines that are new. Returns false if not all of the old file could be read. */
static bool end_copy (void) {
    if (!job.at_line_start) {
        fputc('\n', job.new);
    }
    for (int i = 0; i < job.parts.count; i++) {
        write_part(job.new, &job.parts.part[i]);
    }
    bool ok = !ferror(job.old);
    fclose(job.old);        // Before the new file takes its name
    job.old = NULL;
    return ok;
}

/** Read the first line and split the new sessions into months. */
static bool begin_copy (playtime_db_t *db) {
    job.old = fopen(job.path, "rb");
    if (!job.old) {
        return false;
    }
    setvbuf(job.old, NULL, _IOFBF, BUFFER_SIZE);
    if (!fgets(job.line, sizeof(job.line), job.old)) {
        return false;
    }
    job.at_line_start = true;
    if (strncmp(job.line, COUNTED, strlen(COUNTED)) == 0) {
        mark_counted(db, job.line);
    }
    size_t length = snprintf(job.counted, sizeof(job.counted), COUNTED);
    for (uint32_t i = 0; i < db->session_count; i++) {
        const playtime_new_session_t *session = &db->sessions[i];
        if (session->is_open) {
            continue;
        }
        if (!session->is_counted && !add_session(&job.parts, session->game, session->started_at, session->seconds)) {
            return false;
        }
        length += snprintf(job.counted + length, sizeof(job.counted) - length, "%" PRId64 " ", session->started_at);
        if (length >= sizeof(job.counted) - 1) {
            return false;       // Can't happen: more than 64 sessions
        }
    }
    return true;
}

static bool begin_file (const char *first_line) {
    job.new = safe_file_open(job.path);
    if (!job.new) {
        return false;
    }
    setvbuf(job.new, NULL, _IOFBF, BUFFER_SIZE);
    fprintf(job.new, "%s\n", first_line);
    return true;
}

bool playtime_months_stop (void) {
    bool was_running = job.next != IDLE;
    if (job.old) {
        fclose(job.old);
    }
    if (job.new) {
        safe_file_discard(job.new, job.path);
    }
    free(job.parts.part);
    free(job.path);
    memset(&job, 0, sizeof(job));
    return was_running;
}

static months_step_t begin (const char *path, playtime_db_t *db, int64_t now) {
    int64_t size;
    if (safe_file_check(path, &size, NULL) == FILE_ERROR) {
        return MONTHS_FAILED;
    }
    if (size > 0 ? !has_new_session(db) : !playtime_months_is_date(now)) {
        return MONTHS_DONE;     // Without a clock there are no new sessions, and the recent ones wait for it
    }
    job.path = strdup(path);
    if (!job.path) {
        return MONTHS_FAILED;
    }
    if (size > 0) {
        if (!begin_copy(db)) {
            return MONTHS_FAILED;
        }
        job.next = OPEN;
        return job.parts.count > 0 ? MONTHS_GO_ON : MONTHS_DONE;
    }
    for (uint32_t i = 0; i < db->session_count; i++) {
        db->sessions[i].is_counted = false;     // Someone removed the file
    }
    job.next = CREATE;
    return begin_file(COUNTED) ? MONTHS_GO_ON : MONTHS_FAILED;
}

static months_step_t go_on (const char *path, playtime_db_t *db, int64_t now, uint64_t recent_max) {
    uint64_t start = get_ticks_us();
    switch (job.next) {
        case IDLE:
            return begin(path, db, now);
        case OPEN:
            job.next = COPY;
            return begin_file(job.counted) ? MONTHS_GO_ON : MONTHS_FAILED;
        case CREATE:
            for (; job.entry < db->count; job.entry++) {
                if (get_ticks_us() - start > STEP_US) {
                    return MONTHS_GO_ON;
                }
                if (!write_recent(db, &db->entries[job.entry], now, recent_max)) {
                    return MONTHS_FAILED;
                }
            }
            job.next = SAVE;
            return MONTHS_GO_ON;
        case COPY:
            do {
                if (get_ticks_us() - start > STEP_US) {
                    return ferror(job.new) ? MONTHS_FAILED : MONTHS_GO_ON;
                }
                copy_line();
            } while (fgets(job.line, sizeof(job.line), job.old));
            job.next = SAVE;
            return end_copy() ? MONTHS_GO_ON : MONTHS_FAILED;
        default: {
            FILE *file = job.new;
            job.new = NULL;
            if (!safe_file_commit(file, job.path)) {
                return MONTHS_FAILED;
            }
            if (!job.counted[0]) {
                playtime_months_stop();     // That was the first file. The sessions of the list come next.
                return MONTHS_GO_ON;
            }
            mark_counted(db, job.counted);
            return MONTHS_DONE;
        }
    }
}

months_step_t playtime_months_step (const char *path, playtime_db_t *db, int64_t now, uint64_t recent_max) {
    months_step_t step = go_on(path, db, now, recent_max);
    if (step != MONTHS_GO_ON) {
        playtime_months_stop();
    }
    return step;
}
