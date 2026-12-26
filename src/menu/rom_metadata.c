/**
 * @file rom_metadata.c
 * @brief ROM metadata loading from curated metadata directories
 * @ingroup menu
 */

#include <ctype.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "game_texts.h"
#include "menu_paths.h"
#include "path.h"
#include "rom_info.h"
#include "rom_metadata.h"
#include "utils/fs.h"


static void metadata_copy_if_empty (char *destination, size_t destination_length, const char *source) {
    if ((destination == NULL) || (source == NULL) || (destination_length == 0)) {
        return;
    }

    if ((destination[0] != '\0') || (source[0] == '\0')) {
        return;
    }

    snprintf(destination, destination_length, "%s", source);
}

/** Returns false if there is no such file. */
static bool read_text_file_to_buffer (const char *path, char *buffer, size_t buffer_length) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }

    size_t bytes_read = fread(buffer, 1, buffer_length - 1, file);
    buffer[bytes_read] = '\0';
    fclose(file);
    return true;
}

/** A text about the game in a file of its own. */
typedef struct {
    const char *key;            // In the [curated] section of metadata.ini, names another file
    const char *default_file;   // NULL if the text only exists when metadata.ini names it
    size_t offset;
    size_t size;
} text_field_t;

#define TEXT_FIELD(key, field, file) \
    { key, file, offsetof(rom_info_t, metadata.field), sizeof(((rom_info_t *)0)->metadata.field) }

/** The key of the first one is in the [meta] section. */
static const text_field_t text_fields[] = {
    TEXT_FIELD("long-desc", long_desc, NULL),
    TEXT_FIELD("description", long_desc, "description.txt"),
    TEXT_FIELD("hook", hook, "hook.txt"),
    TEXT_FIELD("why_play", why_play, "why_play.txt"),
    TEXT_FIELD("vibe", vibe, "vibe.txt"),
    TEXT_FIELD("notable", notable, "notable.txt"),
    TEXT_FIELD("context", context, "context.txt"),
    TEXT_FIELD("play_curator_note", play_curator_note, "play_curator_note.txt"),
    TEXT_FIELD("tags", tags, "tags.txt"),
    TEXT_FIELD("warnings", warnings, "warnings.txt"),
    TEXT_FIELD("museum_card", museum_card, "museum_card.txt"),
    TEXT_FIELD("trivia_museum", trivia_museum, "trivia_museum.txt"),
    TEXT_FIELD("oddities", oddities, "oddities.txt"),
    TEXT_FIELD("design_quirks", design_quirks, "design_quirks.txt"),
    TEXT_FIELD("discovery_prompts", discovery_prompts, "discovery_prompts.txt"),
    TEXT_FIELD("curator", curator, "curator.txt"),
    TEXT_FIELD("museum", museum, "museum.txt"),
    TEXT_FIELD("trivia", trivia, "trivia.txt"),
    TEXT_FIELD("reception", reception, "reception.txt"),
};

#define TEXT_FIELD_COUNT    ((int)(sizeof(text_fields) / sizeof(text_fields[0])))
#define TEXT_LONG_DESC      (0)
#define TEXT_DESCRIPTION    (1)

typedef enum { STAGE_INI, STAGE_PACK, STAGE_TEXTS } loader_stage_t;

struct rom_metadata_loader_s {
    path_t *directory;
    rom_info_t *rom_info;
    path_t *game_directory;     // Comes after the directory of this exact ROM
    game_texts_t *pack;         // The same directory in the pack
    loader_stage_t stage;       // In the current directory
    bool ini_loaded;
    bool region_directory;      // The parent is for all regions
    int next;                   // Next text to read
    bool may_be_file[TEXT_FIELD_COUNT];     // Otherwise it can only be in the pack
    char files[TEXT_FIELD_COUNT][128];
};

/** Pre-scanned directory listing to avoid per-file stat() calls. */
#define DIR_LISTING_MAX 48
typedef struct {
    char names[DIR_LISTING_MAX][64];
    int count;
    bool scanned;
} dir_listing_t;

static void dir_listing_scan(dir_listing_t *listing, const char *dir_path) {
    listing->count = 0;
    listing->scanned = true;
    if (!dir_path) {
        return;
    }
    dir_t info;
    int result = dir_findfirst(dir_path, &info);
    // Always read to the end: stopping early leaks the open directory.
    while (result == 0) {
        if (info.d_type != DT_DIR) {
            if ((listing->count < DIR_LISTING_MAX) && (strlen(info.d_name) < sizeof(listing->names[0]))) {
                strcpy(listing->names[listing->count++], info.d_name);
            } else {
                // The listing is incomplete, so the files have to be opened to find out if they exist.
                listing->scanned = false;
            }
        }
        result = dir_findnext(dir_path, &info);
    }
}

static bool dir_listing_contains(const dir_listing_t *listing, const char *filename) {
    for (int i = 0; i < listing->count; i++) {
        if (strcasecmp(listing->names[i], filename) == 0) {
            return true;
        }
    }
    return false;
}

static char *trim_whitespace (char *string) {
    if (string == NULL) {
        return NULL;
    }

    while ((*string != '\0') && isspace((unsigned char)*string)) {
        string++;
    }

    size_t length = strlen(string);
    while ((length > 0) && isspace((unsigned char)string[length - 1])) {
        string[--length] = '\0';
    }

    return string;
}

static void lowercase_ascii (char *string) {
    if (string == NULL) {
        return;
    }
    for (; *string != '\0'; string++) {
        *string = (char)tolower((unsigned char)*string);
    }
}

static int32_t parse_release_year_from_value (const char *value) {
    if (value == NULL) {
        return -1;
    }

    size_t len = strlen(value);
    if (len < 4) {
        return -1;
    }
    for (size_t pos = 0; pos <= len - 4; pos++) {
        const char *cursor = &value[pos];
        if (!isdigit((unsigned char)cursor[0]) ||
            !isdigit((unsigned char)cursor[1]) ||
            !isdigit((unsigned char)cursor[2]) ||
            !isdigit((unsigned char)cursor[3])) {
            continue;
        }

        int32_t year = (int32_t)((cursor[0] - '0') * 1000 +
                                 (cursor[1] - '0') * 100 +
                                 (cursor[2] - '0') * 10 +
                                 (cursor[3] - '0'));
        if ((year >= 1980) && (year <= 2099)) {
            return year;
        }
    }

    return -1;
}

static bool parse_player_count_from_value(const char *value, int32_t *out_min, int32_t *out_max) {
    if (!value || !out_min || !out_max) {
        return false;
    }

    char normalized[128];
    snprintf(normalized, sizeof(normalized), "%s", value);
    lowercase_ascii(normalized);
    char *trimmed = trim_whitespace(normalized);
    if (trimmed[0] == '\0') {
        return false;
    }

    if (strncmp(trimmed, ">=", 2) == 0) {
        int32_t parsed = (int32_t)atoi(trimmed + 2);
        if (parsed > 0) {
            *out_min = parsed;
            *out_max = 99;
            return true;
        }
    }
    if (strncmp(trimmed, "<=", 2) == 0) {
        int32_t parsed = (int32_t)atoi(trimmed + 2);
        if (parsed > 0) {
            *out_min = 1;
            *out_max = parsed;
            return true;
        }
    }
    if (strncmp(trimmed, "up to ", 6) == 0) {
        int32_t parsed = (int32_t)atoi(trimmed + 6);
        if (parsed > 0) {
            *out_min = 1;
            *out_max = parsed;
            return true;
        }
    }

    int32_t values[2] = {0};
    int value_count = 0;
    for (char *cursor = trimmed; *cursor != '\0'; ) {
        if (!isdigit((unsigned char)*cursor)) {
            cursor++;
            continue;
        }

        char *end = cursor;
        long parsed = strtol(cursor, &end, 10);
        if ((end == cursor) || (parsed <= 0)) {
            break;
        }
        if (value_count < 2) {
            values[value_count++] = (int32_t)parsed;
        }
        cursor = end;
    }

    if (value_count == 0) {
        return false;
    }
    if (strchr(trimmed, '+') != NULL) {
        *out_min = values[0];
        *out_max = 99;
        return true;
    }
    if (value_count >= 2) {
        *out_min = values[0];
        *out_max = values[1];
        if (*out_min > *out_max) {
            int32_t swap = *out_min;
            *out_min = *out_max;
            *out_max = swap;
        }
        return true;
    }

    *out_min = values[0];
    *out_max = values[0];
    return true;
}

static int32_t parse_age_rating_from_value(const char *value) {
    if (!value || value[0] == '\0') {
        return -1;
    }

    while (*value == ' ' || *value == '\t') {
        value++;
    }

    char *parse_end = NULL;
    long parsed = strtol(value, &parse_end, 10);
    if (parse_end == value || parsed < 0 || parsed > 18) {
        return -1;
    }

    while (*parse_end == ' ' || *parse_end == '\t') {
        parse_end++;
    }

    if (*parse_end == '+') {
        parse_end++;
    }
    while (*parse_end == ' ' || *parse_end == '\t') {
        parse_end++;
    }

    return (*parse_end == '\0') ? (int32_t)parsed : -1;
}

static rom_esrb_age_rating_t parse_esrb_age_rating_from_value(const char *value) {
    if (!value || value[0] == '\0') {
        return ROM_ESRB_AGE_RATING_NONE;
    }

    while (*value == ' ' || *value == '\t') {
        value++;
    }

    char *parse_end = NULL;
    long parsed = strtol(value, &parse_end, 10);
    if (parse_end != value) {
        while (*parse_end == ' ' || *parse_end == '\t') {
            parse_end++;
        }
        if (*parse_end == '\0' && parsed >= ROM_ESRB_AGE_RATING_NONE && parsed <= ROM_ESRB_AGE_RATING_ADULT) {
            return (rom_esrb_age_rating_t)parsed;
        }
    }

    if (strcasecmp(value, "e") == 0 || strcasecmp(value, "everyone") == 0) {
        return ROM_ESRB_AGE_RATING_EVERYONE;
    }
    if (strcasecmp(value, "e10+") == 0 ||
        strcasecmp(value, "everyone 10+") == 0 ||
        strcasecmp(value, "everyone10+") == 0 ||
        strcasecmp(value, "everyone 10 plus") == 0) {
        return ROM_ESRB_AGE_RATING_EVERYONE_10_PLUS;
    }
    if (strcasecmp(value, "t") == 0 || strcasecmp(value, "teen") == 0) {
        return ROM_ESRB_AGE_RATING_TEEN;
    }
    if (strcasecmp(value, "m") == 0 || strcasecmp(value, "mature") == 0 || strcasecmp(value, "mature 17+") == 0) {
        return ROM_ESRB_AGE_RATING_MATURE;
    }
    if (strcasecmp(value, "ao") == 0 || strcasecmp(value, "adults only") == 0 || strcasecmp(value, "adults only 18+") == 0) {
        return ROM_ESRB_AGE_RATING_ADULT;
    }

    return ROM_ESRB_AGE_RATING_NONE;
}

/** Remember the first file that metadata.ini names for a text. */
static void set_text_file (rom_metadata_loader_t *loader, int field, const char *name) {
    if (loader->files[field][0] == '\0') {
        snprintf(loader->files[field], sizeof(loader->files[field]), "%s", name);
    }
}

typedef struct {
    bool in_meta;
    bool in_curated;
} ini_section_t;

static void read_ini_line (rom_metadata_loader_t *loader, ini_section_t *section, char *line) {
    rom_info_t *rom_info = loader->rom_info;
    char *cursor = trim_whitespace(line);
    if (*cursor == '\0' || *cursor == ';' || *cursor == '#') {
        return;
    }

    // Handle UTF-8 BOM on first line.
    if ((unsigned char)cursor[0] == 0xEF && (unsigned char)cursor[1] == 0xBB && (unsigned char)cursor[2] == 0xBF) {
        cursor += 3;
        cursor = trim_whitespace(cursor);
    }

    if (*cursor == '[') {
        char *section_end = strchr(cursor, ']');
        if (section_end == NULL) {
            return;
        }
        *section_end = '\0';
        char *section_name = trim_whitespace(cursor + 1);
        lowercase_ascii(section_name);
        section->in_meta = ((strcmp(section_name, "meta") == 0) || (strcmp(section_name, "metadata") == 0));
        section->in_curated = (strcmp(section_name, "curated") == 0);
        return;
    }

    if (!section->in_meta && !section->in_curated) {
        return;
    }

    char *equal_sign = strchr(cursor, '=');
    if (equal_sign == NULL) {
        return;
    }

    *equal_sign = '\0';
    char *key = trim_whitespace(cursor);
    char *value = trim_whitespace(equal_sign + 1);
    lowercase_ascii(key);

    if (section->in_curated) {
        if (strcmp(key, "full_description") == 0) {
            key = "description";
        }
        for (int i = TEXT_DESCRIPTION; i < TEXT_FIELD_COUNT; i++) {
            if (strcmp(key, text_fields[i].key) == 0) {
                set_text_file(loader, i, value);
            }
        }
        return;
    }

    if ((strcmp(key, "name") == 0) || (strcmp(key, "title") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.name, sizeof(rom_info->metadata.name), value);
    } else if ((strcmp(key, "author") == 0) || (strcmp(key, "publisher") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.author, sizeof(rom_info->metadata.author), value);
    } else if ((strcmp(key, "developer") == 0) || (strcmp(key, "dev") == 0) || (strcmp(key, "studio") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.developer, sizeof(rom_info->metadata.developer), value);
    } else if ((strcmp(key, "genre") == 0) || (strcmp(key, "genres") == 0) || (strcmp(key, "category") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.genre, sizeof(rom_info->metadata.genre), value);
    } else if ((strcmp(key, "series") == 0) || (strcmp(key, "franchise") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.series, sizeof(rom_info->metadata.series), value);
    } else if ((strcmp(key, "modes") == 0) || (strcmp(key, "mode") == 0) || (strcmp(key, "tags") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.modes, sizeof(rom_info->metadata.modes), value);
    } else if (((strcmp(key, "players") == 0) ||
                (strcmp(key, "player-count") == 0) ||
                (strcmp(key, "player_count") == 0) ||
                (strcmp(key, "playercount") == 0)) &&
               (rom_info->metadata.players_max < 0)) {
        int32_t players_min = -1;
        int32_t players_max = -1;
        if (parse_player_count_from_value(value, &players_min, &players_max)) {
            rom_info->metadata.players_min = players_min;
            rom_info->metadata.players_max = players_max;
        }
    } else if (((strcmp(key, "players-min") == 0) || (strcmp(key, "players_min") == 0)) &&
               (rom_info->metadata.players_min < 0)) {
        rom_info->metadata.players_min = (int32_t)atoi(value);
    } else if (((strcmp(key, "players-max") == 0) || (strcmp(key, "players_max") == 0)) &&
               (rom_info->metadata.players_max < 0)) {
        rom_info->metadata.players_max = (int32_t)atoi(value);
    } else if ((strcmp(key, "short-desc") == 0) || (strcmp(key, "short_desc") == 0) || (strcmp(key, "summary") == 0)) {
        metadata_copy_if_empty(rom_info->metadata.short_desc, sizeof(rom_info->metadata.short_desc), value);
    } else if (strcmp(key, text_fields[TEXT_LONG_DESC].key) == 0) {
        set_text_file(loader, TEXT_LONG_DESC, value);
    } else if (((strcmp(key, "age-rating") == 0) || (strcmp(key, "age_rating") == 0)) &&
               (rom_info->metadata.age_rating < 0)) {
        int32_t parsed = parse_age_rating_from_value(value);
        if (parsed >= 0) {
            rom_info->metadata.age_rating = parsed;
        }
    } else if (((strcmp(key, "esrb") == 0) ||
                (strcmp(key, "esrb-rating") == 0) ||
                (strcmp(key, "esrb_rating") == 0) ||
                (strcmp(key, "esrb-age-rating") == 0) ||
                (strcmp(key, "esrb_age_rating") == 0)) &&
               (rom_info->metadata.esrb_age_rating == ROM_ESRB_AGE_RATING_NONE)) {
        rom_esrb_age_rating_t parsed = parse_esrb_age_rating_from_value(value);
        if (parsed != ROM_ESRB_AGE_RATING_NONE) {
            rom_info->metadata.esrb_age_rating = parsed;
        }
    } else if (((strcmp(key, "release-date") == 0) ||
                (strcmp(key, "release_date") == 0) ||
                (strcmp(key, "releaseyear") == 0) ||
                (strcmp(key, "release-year") == 0) ||
                (strcmp(key, "year") == 0)) &&
               (rom_info->metadata.release_year < 0)) {
        int32_t year = parse_release_year_from_value(value);
        if (year >= 0) {
            rom_info->metadata.release_year = year;
        }
    }
}

/** What is in the directory comes first. The pack only adds what is missing. */
static void load_metadata_file (rom_metadata_loader_t *loader) {
    memset(loader->files, 0, sizeof(loader->files));
    path_t *path = path_clone_push(loader->directory, "metadata.ini");
    FILE *file = fopen(path_get(path), "rb");
    path_free(path);
    if (!file) {
        return;
    }
    loader->ini_loaded = true;
    ini_section_t section = {0};
    char line[512];
    while (fgets(line, sizeof(line), file) != NULL) {
        read_ini_line(loader, &section, line);
    }
    fclose(file);
}

/** The pack for this exact ROM is there from the start. */
static void load_pack (rom_metadata_loader_t *loader) {
    if (!loader->game_directory) {
        const char *directory = path_get(loader->directory);
        char prefix[16];
        snprintf(prefix, sizeof(prefix), "%.*s", (int)(strstr(directory, ":/") - directory) + 2, directory);
        char game_code[4];
        memcpy(game_code, loader->rom_info->game_code, sizeof(game_code));
        if (!loader->region_directory) {
            game_code[3] = '\0';
        }
        loader->pack = game_texts_load(prefix, game_code);
    }

    const char *text = game_texts_get(loader->pack, "metadata.ini");
    loader->ini_loaded = loader->ini_loaded || text;
    ini_section_t section = {0};
    char line[512];
    while (text && *text) {
        size_t length = strcspn(text, "\n");
        snprintf(line, sizeof(line), "%.*s", (int)length, text);
        read_ini_line(loader, &section, line);
        text += length + (text[length] == '\n');
    }
    for (int i = 0; i < TEXT_FIELD_COUNT; i++) {
        if (text_fields[i].default_file) {
            set_text_file(loader, i, text_fields[i].default_file);
        }
    }
}

/** One directory scan is cheaper than trying to open each. */
static void find_text_files (rom_metadata_loader_t *loader) {
    dir_listing_t *listing = malloc(sizeof(dir_listing_t));
    if (listing) {
        dir_listing_scan(listing, path_get(loader->directory));
    }
    for (int i = 0; i < TEXT_FIELD_COUNT; i++) {
        loader->may_be_file[i] = !listing || !listing->scanned || dir_listing_contains(listing, loader->files[i]);
    }
    free(listing);
}

/** Returns whether the card was read. */
static bool read_text (rom_metadata_loader_t *loader, int index) {
    const text_field_t *field = &text_fields[index];
    char *buffer = (char *)loader->rom_info + field->offset;
    if (loader->files[index][0] == '\0' || buffer[0] != '\0') {
        return false;
    }
    bool found = false;
    if (loader->may_be_file[index]) {
        path_t *path = path_clone_push(loader->directory, loader->files[index]);
        found = read_text_file_to_buffer(path_get(path), buffer, field->size);
        path_free(path);
    }
    if (!found) {
        const char *text = game_texts_get(loader->pack, loader->files[index]);
        snprintf(buffer, field->size, "%s", text ? text : "");
    }
    return loader->may_be_file[index];
}

/** Continue with the next directory if the last one didn't say enough. */
static bool use_next_directory (rom_metadata_loader_t *loader) {
    const rom_info_t *rom_info = loader->rom_info;
    bool has_primary = (rom_info->metadata.name[0] != '\0') &&
                       (rom_info->metadata.short_desc[0] != '\0' || rom_info->metadata.long_desc[0] != '\0');
    if (has_primary) {
        return false;
    }
    if (loader->game_directory) {
        path_free(loader->directory);
        loader->directory = loader->game_directory;
        loader->game_directory = NULL;
    } else if (loader->region_directory) {
        loader->region_directory = false;
        path_pop(loader->directory);
    } else {
        return false;
    }
    free(loader->pack);
    loader->pack = NULL;
    loader->ini_loaded = false;
    loader->stage = STAGE_INI;
    return true;
}

static path_t *own_directory (const char *storage_prefix, uint64_t check_code) {
    char name[24];
    snprintf(name, sizeof(name), "rom/%016" PRIX64, check_code);
    path_t *directory = path_init(storage_prefix, MENU_DIR_METADATA);
    path_push(directory, name);
    return directory;
}

path_t *rom_metadata_own_directory (const char *storage_prefix, uint64_t check_code) {
    path_t *directory = own_directory(storage_prefix, check_code);
    if (!directory_exists(path_get(directory))) {
        path_free(directory);
        return NULL;
    }
    return directory;
}

/** Returns the directory for the game code, and in `own` the one of this exact ROM if it exists, on the card or in the pack. */
static path_t *get_metadata_directory (path_t *rom_path, const rom_info_t *rom_info, path_t **own, game_texts_t **own_pack) {
    char *full_path = path_get(rom_path);
    char *prefix_end = full_path ? strstr(full_path, ":/") : NULL;
    char prefix[16];
    if (prefix_end == NULL || (size_t)(prefix_end - full_path) + 2 >= sizeof(prefix)) {
        return NULL;
    }
    snprintf(prefix, sizeof(prefix), "%.*s", (int)(prefix_end - full_path) + 2, full_path);

    path_t *directory = path_init(prefix, MENU_DIR_METADATA);
    for (size_t i = 0; i < 4; i++) {
        char component[2] = { rom_info->game_code[i], '\0' };
        if (component[0] == '\0') {
            path_free(directory);
            return NULL;
        }
        path_push(directory, component);
    }
    *own_pack = game_texts_load_own(prefix, rom_info->check_code);
    *own = *own_pack ? own_directory(prefix, rom_info->check_code) : rom_metadata_own_directory(prefix, rom_info->check_code);
    return directory;
}

rom_metadata_loader_t *rom_metadata_loader_start (path_t *rom_path, rom_info_t *rom_info) {
    if ((rom_path == NULL) || (rom_info == NULL)) {
        return NULL;
    }
    rom_metadata_loader_t *loader = calloc(1, sizeof(rom_metadata_loader_t));
    if (!loader) {
        return NULL;
    }
    loader->rom_info = rom_info;
    loader->region_directory = true;
    path_t *own = NULL;
    loader->directory = get_metadata_directory(rom_path, rom_info, &own, &loader->pack);
    if (!loader->directory) {
        free(loader);
        return NULL;
    }
    if (own) {
        loader->game_directory = loader->directory;
        loader->directory = own;
    } else {
        // Reads the directories above it into the cache, so that the next step is not all of the work.
        directory_exists(path_get(loader->directory));
    }
    return loader;
}

bool rom_metadata_loader_step (rom_metadata_loader_t *loader) {
    if (!loader) {
        return false;
    }
    switch (loader->stage) {
        case STAGE_INI:
            load_metadata_file(loader);
            loader->stage = STAGE_PACK;
            return true;
        case STAGE_PACK:
            load_pack(loader);
            loader->stage = STAGE_TEXTS;
            loader->next = 0;
            return true;
        default:
            break;
    }
    if (loader->ini_loaded && loader->next == 0) {
        find_text_files(loader);
    }
    while (loader->ini_loaded && loader->next < TEXT_FIELD_COUNT) {
        if (read_text(loader, loader->next++)) {
            return true;
        }
    }
    return use_next_directory(loader);
}

void rom_metadata_loader_free (rom_metadata_loader_t *loader) {
    if (loader) {
        path_free(loader->directory);
        if (loader->game_directory) {
            path_free(loader->game_directory);
        }
        free(loader->pack);
        free(loader);
    }
}

void rom_metadata_load (path_t *rom_path, rom_info_t *rom_info, bool include_long_description) {
    rom_metadata_loader_t *loader = rom_metadata_loader_start(rom_path, rom_info);
    if (!loader) {
        return;
    }
    if (include_long_description) {
        while (rom_metadata_loader_step(loader)) {
        }
    } else {
        do {
            load_metadata_file(loader);
            load_pack(loader);
        } while (use_next_directory(loader));
    }
    rom_metadata_loader_free(loader);
}
