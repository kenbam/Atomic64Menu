#include <unistd.h>

#include "host.h"

#include "libdragon.h"
#include "menu/box_scans.h"
#include "menu/manual_file.h"
#include "menu/path.h"

#define FOLDER      "sd:/menu/metadata/N/G/E/E"
#define START       (1024)      // Of the game in the pack
#define WIDE        (1024)

/* The console is big endian, so here the numbers are written as the test computer has them. */
typedef struct { uint32_t offset; uint16_t width, height; } entry_t;
static struct {
    uint32_t magic;
    uint16_t version, sheets;
    uint32_t table_size, checksum;
    entry_t entries[3];
} game = { .magic = 0x4D414E4C, .version = 1, .sheets = 1, .table_size = 24 };

static bool can_read = true;
static int frames, files_open;

bool async_file_open_path (async_file_t *async, const char *path) { memset(async, 0, sizeof(*async)); async->file = fopen(path, "rb"); files_open += async->file != NULL; return async->file; }
int64_t async_file_get_size (async_file_t *async) { return fseek(async->file, 0, SEEK_END) == 0 ? ftell(async->file) : -1; }
void async_file_close (async_file_t *async) { CHECK(async->file && files_open-- > 0); fclose(async->file); }
bool async_file_go_to (async_file_t *async, uint32_t offset) { CHECK(async->file && offset > 0); return frames-- == 0; }
bool async_file_read_now (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    return can_read && fseek(async->file, offset, SEEK_SET) == 0 && fread(out, 1, size, async->file) == size;
}
void async_file_cancel (async_file_t *async) {}
bool native_image_read_header (const uint8_t *bytes, int max_width, int max_height, int *width, int *height) { return false; }

static void write_pack (uint32_t magic, uint32_t count, uint32_t start, long size) {
    game.checksum = 2166136261u;
    for (const uint32_t *word = (const uint32_t *)game.entries; word < (const uint32_t *)(&game + 1); word++) {
        game.checksum = (game.checksum ^ *word) * 16777619u;
    }
    uint64_t key = path_make_key(FOLDER);
    uint64_t keys[] = { key - 1, key, key + 1 };
    uint32_t starts[] = { 512, start, 512 };
    FILE *f = fopen("menu/boxes-large.pack", "wb");
    CHECK(f && fwrite(&magic, 4, 1, f) == 1 && fwrite(&count, 4, 1, f) == 1 && fwrite(keys, sizeof(keys), 1, f) == 1
        && fwrite(starts, sizeof(starts), 1, f) == 1 && fseek(f, start, SEEK_SET) == 0 && fwrite(&game, sizeof(game), 1, f) == 1
        && ftruncate(fileno(f), size) == 0 && fclose(f) == 0);
}

static bool open_kind (box_scans_kind_t kind, const char *folder) {
    frames = 3;
    if (!box_scans_open("", kind, folder)) {
        CHECK(box_scans_poll() == BOX_SCANS_FAILED);
        return false;
    }
    for (int i = 0; i < 3; i++) {
        CHECK(box_scans_poll() == BOX_SCANS_GOES_ON && manual_file_count() == 0);
    }
    box_scans_state_t state = box_scans_poll();
    CHECK(state != BOX_SCANS_GOES_ON && box_scans_poll() == BOX_SCANS_FAILED);
    return state == BOX_SCANS_OPEN;
}

static bool opens (const char *folder) {
    bool ok = open_kind(BOX_SCANS_BOX, folder);
    manual_file_close();
    CHECK(files_open == 0);
    return ok;
}

int main (void) {
    const uint32_t magic = 0x42584C31;
    const int strip = BLOCK_IMAGE_STRIP_BYTES(WIDE);
    CHECK(strip <= MANUAL_STRIP_BYTES_WIDE && !opens(FOLDER));
    CHECK(system("mkdir -p menu") == 0);

    game.entries[0] = (entry_t) { 512, 64, 16 };
    game.entries[1] = (entry_t) { 4096, WIDE, 65 };
    const long size = START + 4096 + (2 * strip);
    write_pack(magic, 3, START, size);
    CHECK(open_kind(BOX_SCANS_BOX, FOLDER) && manual_file_is_wide() && manual_file_count() == 1);
    const manual_picture_t *picture = manual_file_get(BOX_SCANS_BACK, MANUAL_PAGE);
    CHECK(picture->offset == START + 4096 && picture->strip_bytes == strip && picture->size == 2 * strip);
    manual_file_close();
    CHECK(!manual_file_is_wide() && !opens("sd:/menu/metadata/N/K/T/E"));
    CHECK(!open_kind(BOX_SCANS_LABEL, FOLDER) && rename("menu/boxes-large.pack", "menu/labels-large.pack") == 0);
    CHECK(!opens(FOLDER) && open_kind(BOX_SCANS_LABEL, FOLDER));
    manual_file_close();
    CHECK(rename("menu/labels-large.pack", "menu/boxes-large.pack") == 0);

    // Somebody goes away or takes the other thing before the pictures are open
    CHECK(box_scans_open("", BOX_SCANS_BOX, FOLDER) && box_scans_open("", BOX_SCANS_BOX, FOLDER) && files_open == 1);
    box_scans_cancel();
    box_scans_cancel();
    CHECK(files_open == 0 && box_scans_poll() == BOX_SCANS_FAILED);

    can_read = false;
    CHECK(!opens(FOLDER));
    can_read = true;
    frames = 0;
    CHECK(box_scans_open("", BOX_SCANS_BOX, FOLDER));
    can_read = false;
    CHECK(box_scans_poll() == BOX_SCANS_FAILED && files_open == 0);
    can_read = true;
    CHECK(opens(FOLDER));

    // A manual can't have such wide pictures, because its cache works without an Expansion Pak too.
    FILE *f = fopen("wide.manual", "wb");
    CHECK(f && fwrite(&game, sizeof(game), 1, f) == 1 && ftruncate(fileno(f), size) == 0 && fclose(f) == 0);
    CHECK(!manual_file_open("wide.manual"));

    write_pack(magic, 3, START, size - 1);      // A copy that stopped too early
    CHECK(!opens(FOLDER));
    write_pack(magic + 1, 3, START, size);
    CHECK(!opens(FOLDER));
    write_pack(magic, 0xFFFFFFFF, START, size);
    CHECK(!opens(FOLDER));
    write_pack(magic, 8192, START, size);       // More games than are in it
    CHECK(!opens(FOLDER));
    write_pack(magic, 3, START + 4, size + 4);
    CHECK(!opens(FOLDER));
    return 0;
}
