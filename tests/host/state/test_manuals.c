#include <unistd.h>

#include "host.h"
#include <sys/stat.h>

#include "libdragon.h"
#include "menu/manual_file.h"
#include "menu/manuals.h"
#include "menu/native_image.h"

#define FILE_NAME   "test.manual"
#define SHEETS      (3)

/* The console is big endian, so here the numbers are written as the test computer has them. */
typedef struct { uint32_t offset; uint16_t width, height; } entry_t;
static struct {
    uint32_t magic;
    uint16_t version, sheets;
    uint32_t table_size, checksum;
    entry_t entries[SHEETS * 3];
} front = { .magic = 0x4D414E4C, .version = 1, .sheets = SHEETS };

static int opened;

bool async_file_open_path (async_file_t *async, const char *path) { opened++; memset(async, 0, sizeof(*async)); async->file = fopen(path, "rb"); return async->file; }
int64_t async_file_get_size (async_file_t *async) { return fseek(async->file, 0, SEEK_END) == 0 ? ftell(async->file) : -1; }
void async_file_close (async_file_t *async) { fclose(async->file); }
bool async_file_read_now (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    return fseek(async->file, offset, SEEK_SET) == 0 && fread(out, 1, size, async->file) == size;
}
void async_file_cancel (async_file_t *async) {}

bool native_image_read_header (const uint8_t *bytes, int max_width, int max_height, int *width, int *height) {
    *width = 1001;
    *height = 700;
    return bytes[0] == 'x';
}

static void write_front (size_t size) {
    front.table_size = sizeof(front.entries);
    front.checksum = 2166136261u;
    for (const uint32_t *word = (const uint32_t *)front.entries; word < (const uint32_t *)(&front + 1); word++) {
        front.checksum = (front.checksum ^ *word) * 16777619u;
    }
    FILE *f = fopen(FILE_NAME, "wb");
    CHECK(f && fwrite(&front, sizeof(front), 1, f) == 1 && ftruncate(fileno(f), size) == 0 && fclose(f) == 0);
}

static bool opens (void) {
    bool ok = manual_file_open(FILE_NAME);
    manual_file_close();
    return ok;
}

static void test_file (void) {
    uint32_t offset = 8192;
    for (int i = 0; i < SHEETS * 3; i++) {
        if (i != 5) {       // The second sheet has only one page
            front.entries[i] = (entry_t) { offset, 64, 16 };
            offset += 2560;     // One strip is 128 + 64 * 32 bytes
        }
    }
    write_front(offset);

    CHECK(manual_file_open(FILE_NAME) && manual_file_count() == SHEETS && !manual_file_is_old() && manual_file_is_known(2));
    CHECK(manual_file_get(1, MANUAL_PAGE)->offset == 8192 + (4 * 2560) && manual_file_get(1, MANUAL_PAGE_RIGHT)->width == 0);
    CHECK(manual_file_get(2, MANUAL_SHEET)->strip_bytes == 128 + (64 * 32) && manual_file_get(2, MANUAL_SHEET)->size == 128 + (64 * 32));
    async_file_t *file = manual_file_use(2);
    opened = 0;
    CHECK(file && manual_file_use(0) == file && opened == 0);
    manual_file_failed();
    CHECK(manual_file_use(0) && opened == 1);
    manual_file_close();

    // A copy that stopped in the middle, or a picture that can't be right
    write_front(offset - 513);
    CHECK(!opens());
    entry_t good = front.entries[4];
    entry_t bad[] = { { 0xFFFFFE00, 64, 16 }, { 8193, 64, 16 }, { 8192, 56, 16 }, { 8192, 1040, 16 }, { 7680, 608, 16 }, { 8192, 64, 1025 }, { 8192, 0, 16 }, { 8192, 64, 0 } };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        front.entries[4] = bad[i];
        write_front(offset);
        CHECK(!opens());
    }
    front.entries[4] = good;
    write_front(offset);
    CHECK(opens());

    // Any damaged byte in front of the pictures is noticed.
    for (size_t i = 0; i < sizeof(front); i++) {
        FILE *f = fopen(FILE_NAME, "r+b");
        fseek(f, i, SEEK_SET);
        fputc(((uint8_t *)&front)[i] ^ (1 << (i % 8)), f);
        fclose(f);
        CHECK(!opens());
        write_front(offset);
    }
    truncate(FILE_NAME, 7);
    CHECK(!opens());
    CHECK(!manual_file_open("missing.manual") && !manual_file_open("missing") && manual_file_count() == 0);
}

static void test_old (void) {
    mkdir("old", 0777);
    mkdir("old/p", 0777);
    write_file("old/manifest.ini", "[manual]\npage_count=3\nstart_page=2\npages_dir=p\n");
    write_file("old/p/0001.png.nimg", "x             16");
    write_file("old/p/0003.png.nimg", "x             16");
    CHECK(manual_file_open("old") && manual_file_count() == 3 && manual_file_start() == 1 && manual_file_is_old() && !manual_file_is_known(0));
    const manual_picture_t *picture = manual_file_get(0, MANUAL_PAGE_RIGHT);
    CHECK(picture && picture->width == 1001 && picture->strip_bytes == 8 * 2002 && picture->size == 700 * 2002 && picture->offset == 16);
    CHECK(manual_file_is_known(0) && !manual_file_get(1, MANUAL_SHEET) && !manual_file_use(1) && manual_file_use(2));
    write_file("old/manifest.ini", "[manual]\npage_count=0\n");
    CHECK(!manual_file_open("old"));
}

static bool finds (const char *rom, const char *code, const char *manual) {
    path_t *path = manuals_find(rom, code);
    bool ok = path ? manual && strcmp(path_last_get(path), manual) == 0 : !manual;
    path_free(path);
    return ok;
}

static void test_names (void) {
    mkdir("menu", 0777);
    manuals_init("./");
    CHECK(finds("sd:/Mario.z64", "NSME", NULL));
    mkdir("menu/manuals", 0777);
    mkdir("menu/manuals/Folder (NABE).manual", 0777);
    const char *const names[] = { "Super Mario 64 (NSME).manual", "Mario (NSMP).manual", "My Game (USA).manual", "Zelda (NZLP).MANUAL", "Notes (NTTE).txt", "(NQQE).manual" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        char path[64];
        snprintf(path, sizeof(path), "menu/manuals/%s", names[i]);
        write_file(path, "x");
    }
    CHECK(finds("sd:/Mario.z64", "NSME", NULL));
    manuals_forget();
    CHECK(finds("sd:/Mario.z64", "NSME", names[0]) && finds("sd:/Mario.z64", "NSMP", names[1]));
    CHECK(finds("sd:/Mario.z64", "NSMJ", names[0]) && finds("sd:/Zelda.z64", "NZLE", names[3]));
    CHECK(finds("sd:/a.b/my game (usa).N64", "NEDE", names[2]) && finds("sd:/x/Other.z64", "NEDE", NULL));
    CHECK(finds("sd:/x.z64", "NABE", NULL) && finds("sd:/x.z64", "NTTE", NULL) && finds("sd:/x", "    ", NULL));
    CHECK(finds("sd:/x.z64", "\0\0\0\0", NULL));
}

int main (void) {
    test_file();
    test_old();
    test_names();
    manuals_init("./missing/");
    return 0;
}
