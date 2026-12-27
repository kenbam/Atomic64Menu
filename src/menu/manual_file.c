/**
 * @file manual_file.c
 * @brief The pictures of a scanned manual
 * @ingroup menu
 *
 * A file has a header, the place and size of three pictures per sheet, and the pictures. All numbers are big endian.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "manual_file.h"
#include "native_image.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/ini_file.h"

#define ROUND_UP(n, d)  ((((n) + (d) - 1) / (d)) * (d))
#define MAGIC           (0x4D414E4C)    /**< "MANL" */
#define VERSION         (1)
#define SHEETS_MAX      (200)
#define SIZE_MAX_PX     (1024)          /**< The RDP can't draw from further inside a picture */
#define LINES_TOGETHER  (8)             /**< Of an older manual, always a multiple of 16 bytes */

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t sheets;
    uint32_t table_size;    /**< Of the table that follows */
    uint32_t checksum;      /**< Of the same */
} header_t;

typedef struct {
    uint32_t offset;
    uint16_t width, height;
} entry_t;

_Static_assert(sizeof(header_t) == 16 && sizeof(entry_t) == 8, "Same size as in the file");

static struct {
    char *path;
    int count;
    int start;
    bool old;
    bool wide;
    uint32_t offset;                // Where it starts in the file
    manual_picture_t *pictures;     // For an older manual one per sheet, with width 0 until it is known
    bool is_open;
    async_file_t async;
    int open_sheet;                 // Of an older manual, whose file is open
} manual;

int manual_file_count (void) {
    return manual.count;
}

int manual_file_start (void) {
    return manual.start;
}

bool manual_file_is_old (void) {
    return manual.old;
}

bool manual_file_is_wide (void) {
    return manual.wide;
}

static bool open_file (void) {
    manual.is_open = async_file_open_path(&manual.async, manual.path);
    return manual.is_open;
}

static void close_file (void) {
    if (manual.is_open) {
        async_file_close(&manual.async);
        manual.is_open = false;
    }
}

void manual_file_failed (void) {
    close_file();
}

void manual_file_cancel (void) {
    if (manual.is_open) {
        async_file_cancel(&manual.async);
    }
}

void manual_file_retry (void) {
    for (int i = 0; manual.old && i < manual.count; i++) {
        manual.pictures[i].unreadable = false;
    }
}

void manual_file_close (void) {
    close_file();
    free(manual.path);
    free(manual.pictures);
    memset(&manual, 0, sizeof(manual));
}

static bool table_is_valid (const header_t *header, const void *table) {
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
    const uint32_t *words = table;
    for (uint32_t i = 0; i < header->table_size / sizeof(uint32_t); i++) {
        checksum = (checksum ^ words[i]) * FNV1A_32_PRIME;
    }
    return checksum == header->checksum;
}

/** Fills in the pictures. Returns false if anything in the table can't be right. */
static bool read_table (const header_t *header, const entry_t *entries, int64_t file_size) {
    int count = header->sheets * MANUAL_PICTURES;
    for (int i = 0; i < count; i++) {
        const entry_t *entry = &entries[i];
        if (entry->width == 0 && i % MANUAL_PICTURES == MANUAL_PAGE_RIGHT) {
            continue;
        }
        if (entry->width == 0 || entry->height == 0 || entry->width > SIZE_MAX_PX || entry->height > SIZE_MAX_PX || entry->width % 16 != 0) {
            return false;
        }
        int strip_bytes = BLOCK_IMAGE_STRIP_BYTES(entry->width);
        int size = ROUND_UP(entry->height, BLOCK_IMAGE_SIZE) / BLOCK_IMAGE_SIZE * strip_bytes;
        if (strip_bytes > (manual.wide ? MANUAL_STRIP_BYTES_WIDE : MANUAL_STRIP_BYTES_MAX) || entry->offset % FS_SECTOR_SIZE != 0
            || (int64_t)manual.offset + entry->offset + size > file_size) {
            return false;
        }
        manual.pictures[i] = (manual_picture_t) {
            .width = entry->width, .height = entry->height, .strip_lines = BLOCK_IMAGE_SIZE, .strip_bytes = strip_bytes, .size = size,
            .offset = manual.offset + entry->offset,
        };
    }
    return true;
}

static bool open_new (void) {
    header_t header;
    if (!open_file() || !async_file_read_now(&manual.async, manual.offset, &header, sizeof(header)) || header.magic != MAGIC || header.version != VERSION
        || header.sheets == 0 || header.sheets > SHEETS_MAX || header.table_size != header.sheets * MANUAL_PICTURES * sizeof(entry_t)) {
        return false;
    }
    entry_t *entries = malloc(header.table_size);
    manual.pictures = calloc(header.sheets * MANUAL_PICTURES, sizeof(*manual.pictures));
    bool ok = entries && manual.pictures && async_file_read_now(&manual.async, manual.offset + sizeof(header), entries, header.table_size)
        && table_is_valid(&header, entries) && read_table(&header, entries, async_file_get_size(&manual.async));
    free(entries);
    manual.count = ok ? header.sheets : 0;
    return ok;
}

static char *make_path (const char *name) {
    char *path = NULL;
    return asprintf(&path, "%s/%s", manual.path, name) < 0 ? NULL : path;
}

static bool open_old (void) {
    char *path = make_path("manifest.ini");
    mini_t *ini = path ? ini_load(path) : NULL;
    free(path);
    if (!ini) {
        return false;
    }
    int count = mini_get_int(ini, "manual", "page_count", 0);
    int start = mini_get_int(ini, "manual", "start_page", 1) - 1;
    char *folder = make_path(mini_get_string(ini, "manual", "pages_dir", "pages"));
    mini_free(ini);

    free(manual.path);
    manual.path = folder;
    if (!folder || count <= 0 || count > SHEETS_MAX || !(manual.pictures = calloc(count, sizeof(*manual.pictures)))) {
        return false;
    }
    manual.old = true;
    manual.open_sheet = -1;
    manual.count = count;
    manual.start = start >= 0 && start < count ? start : 0;
    return true;
}

bool manual_file_open (const char *path) {
    manual_file_close();
    manual.path = strdup(path);
    size_t length = strlen(path);
    bool is_file = length > strlen(MANUAL_EXTENSION) && strcasecmp(path + length - strlen(MANUAL_EXTENSION), MANUAL_EXTENSION) == 0;
    if (!manual.path || !(is_file ? open_new() : open_old())) {
        manual_file_close();
        return false;
    }
    return true;
}

bool manual_file_open_inside (const char *path, uint32_t start) {
    manual_file_close();
    manual.path = strdup(path);
    manual.offset = start;
    manual.wide = true;
    if (start % FS_SECTOR_SIZE != 0 || !manual.path || !open_new()) {
        manual_file_close();
        return false;
    }
    return true;
}

async_file_t *manual_file_use (int sheet) {
    if (manual.is_open && (!manual.old || manual.open_sheet == sheet)) {
        return &manual.async;
    }
    manual_picture_t *picture = &manual.pictures[sheet];
    if (picture->unreadable) {
        return NULL;
    }
    close_file();
    if (!manual.old) {
        return open_file() ? &manual.async : NULL;
    }
    char name[24];
    snprintf(name, sizeof(name), "%04d.png.nimg", sheet + 1);
    char *path = make_path(name);
    if (!path) {
        return NULL;
    }
    int width, height;
    uint8_t header[NATIVE_IMAGE_HEADER_SIZE];
    manual.is_open = async_file_open_path(&manual.async, path);
    free(path);
    if (!manual.is_open || !async_file_read_now(&manual.async, 0, header, sizeof(header))
        || !native_image_read_header(header, SIZE_MAX_PX, SIZE_MAX_PX, &width, &height)) {
        close_file();
        picture->unreadable = true;     // The size stays, because the picture can still be on the screen
        return NULL;
    }
    manual.open_sheet = sheet;
    picture->width = width;
    picture->height = height;
    picture->strip_lines = LINES_TOGETHER;
    picture->strip_bytes = LINES_TOGETHER * picture->width * sizeof(uint16_t);
    picture->size = picture->height * picture->width * sizeof(uint16_t);
    picture->offset = NATIVE_IMAGE_HEADER_SIZE;
    return &manual.async;
}

bool manual_file_is_known (int sheet) {
    return !manual.old || manual.pictures[sheet].width > 0;
}

const manual_picture_t *manual_file_get (int sheet, manual_part_t part) {
    if (!manual.old) {
        return &manual.pictures[(sheet * MANUAL_PICTURES) + part];
    }
    return manual_file_is_known(sheet) || manual_file_use(sheet) ? &manual.pictures[sheet] : NULL;
}
