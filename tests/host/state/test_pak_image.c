#include "host.h"
#include "menu/pak_image.h"

static uint8_t pak[4 * PAK_BANK_SIZE];
static pak_contents_t contents;
static const uint8_t serial[24] = "ABCDEFGHIJKLMNOPQRSTUVW";

// A save with a name in the character set of the pak.
static size_t make_note (uint8_t *note, char letter, int pages) {
    CHECK(pak_note_header_parse("NFZE.01-MARIO", note));
    note[16] = 0x1A + (letter - 'A');
    for (int i = 0; i < pages * PAK_PAGE_SIZE; i++) {
        note[PAK_NOTE_HEADER_SIZE + i] = rand();
    }
    return PAK_NOTE_HEADER_SIZE + (pages * PAK_PAGE_SIZE);
}

static void test_add_and_delete (int banks) {
    int total = (banks * 127) - (PAK_HEADER_PAGES(banks) - 1);
    static uint8_t notes[3][PAK_NOTE_HEADER_SIZE + (100 * PAK_PAGE_SIZE)];
    size_t sizes[3];
    pak_image_format(pak, banks, serial);
    CHECK(pak_image_banks(pak) == banks && memcmp(pak_image_serial(pak), serial, 24) == 0);
    CHECK(pak_image_list(pak, &contents) && contents.count == 0);
    CHECK(contents.total_pages == total && contents.free_pages == total);

    for (int i = 0; i < 3; i++) {
        sizes[i] = make_note(notes[i], 'A' + i, 20 + i);
        CHECK(pak_image_add_note(pak, notes[i], sizes[i]));
    }
    // A hole in the middle, then a save that doesn't fit into it as a whole.
    CHECK(pak_image_delete_note(pak, 1));
    sizes[1] = make_note(notes[1], 'D', 60);
    CHECK(pak_image_add_note(pak, notes[1], sizes[1]));
    CHECK(pak_image_list(pak, &contents) && contents.count == 3 && contents.free_pages == total - 20 - 60 - 22);
    CHECK(strcmp(contents.notes[1].name, "DARIO") == 0 && strcmp(contents.notes[1].game_code, "NFZE") == 0);
    for (int i = 0; i < 3; i++) {
        size_t size;
        uint8_t *note = pak_image_extract_note(pak, contents.notes[i].index, &size);
        CHECK(note && size == sizes[i] && memcmp(note, notes[i], size) == 0);
        free(note);
    }

    // The same save replaces the old one, and only if there is room.
    sizes[0] = make_note(notes[0], 'A', 10);
    CHECK(pak_image_add_note(pak, notes[0], sizes[0]));
    CHECK(pak_image_list(pak, &contents) && contents.count == 3 && contents.free_pages == total - 10 - 60 - 22);
    static uint8_t before[sizeof(pak)];
    static uint8_t huge[PAK_NOTE_HEADER_SIZE + (500 * PAK_PAGE_SIZE)];
    memcpy(before, pak, sizeof(pak));
    CHECK(!pak_image_add_note(pak, huge, make_note(huge, 'A', total - 81)));
    CHECK(memcmp(before, pak, sizeof(pak)) == 0);
    CHECK(pak_image_add_note(pak, huge, make_note(huge, 'A', total - 82)));
    CHECK(pak_image_list(pak, &contents) && contents.free_pages == 0);

    // 16 saves at most.
    pak_image_format(pak, banks, serial);
    for (int i = 0; i < 17; i++) {
        CHECK(pak_image_add_note(pak, notes[0], make_note(notes[0], 'A' + i, 1)) == (i < 16));
    }
}

static void test_damage (void) {
    static uint8_t note[PAK_NOTE_HEADER_SIZE + (20 * PAK_PAGE_SIZE)];
    pak_image_format(pak, 1, serial);
    CHECK(pak_image_add_note(pak, note, make_note(note, 'A', 20)));

    // The second copies are used.
    memset(pak + 0x20, 0xFF, 32);
    memset(pak + 0x100, 0xFF, 256);
    CHECK(pak_image_list(pak, &contents) && contents.notes[0].pages == 20);
    // A change repairs the first table.
    CHECK(pak_image_add_note(pak, note, make_note(note, 'B', 5)));
    memset(pak + 0x200, 0xFF, 256);
    CHECK(pak_image_list(pak, &contents) && contents.count == 2 && contents.notes[1].pages == 5);
    memset(pak + 0x100, 0xFF, 256);
    CHECK(!pak_image_list(pak, &contents) && contents.count == 0);
    memset(pak, 0, 256);
    CHECK(pak_image_banks(pak) == 0 && !pak_image_serial(pak));

    // Two saves that share pages: deleting one keeps the other.
    pak_image_format(pak, 1, serial);
    CHECK(pak_image_add_note(pak, note, make_note(note, 'A', 6)));
    memcpy(pak + 0x320, pak + 0x300, 32);
    pak[0x330] ^= 1;
    CHECK(pak_image_delete_note(pak, 0));
    CHECK(pak_image_list(pak, &contents) && contents.count == 1 && contents.notes[0].pages == 6);

    // Random damage may not crash or hang.
    static uint8_t good[PAK_BANK_SIZE];
    memcpy(good, pak, sizeof(good));
    for (int i = 0; i < 20000; i++) {
        memcpy(pak, good, sizeof(good));
        for (int n = rand() % 8; n >= 0; n--) {
            pak[0x100 + (rand() % 0x400)] = rand();
        }
        uint8_t sum = 0;
        for (int n = 10; n < 256; n++) {
            sum += pak[0x100 + n];
        }
        pak[0x101] = sum;
        size_t size;
        pak_image_list(pak, &contents);
        for (int n = 0; n < contents.count; n++) {
            free(pak_image_extract_note(pak, contents.notes[n].index, &size));
        }
        pak_image_add_note(pak, note, make_note(note, 'C', 3));
        pak_image_delete_note(pak, rand() % 16);
    }
}

static void test_names (void) {
    uint8_t header[PAK_NOTE_HEADER_SIZE];
    pak_note_t note;
    static const char *names[] = { "MARIO KART 64", "A:B?/C.D", "マリオ.1", "ア", "!\"#`*+,-./:=?@.A" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        char text[128];
        snprintf(text, sizeof(text), "NFZE.01-%s", names[i]);
        CHECK(pak_note_header_parse(text, header) && pak_note_header_is_valid(header));
        pak_note_header_describe(header, &note);
        CHECK(strcmp(note.name, names[i]) == 0);
    }
    CHECK(pak_note_header_parse("NFZE.01-A", header) && header[4] == '0' && header[5] == '1' && header[8] == 2);
    CHECK(pak_note_header_parse("4E465A45.3031-A", header) && memcmp(header, "NFZE01", 6) == 0);
    CHECK(!pak_note_header_parse("", header) && !pak_note_header_parse("NFZE.01", header));
    CHECK(!pak_note_header_parse("NFZE.01-", header) && !pak_note_header_parse("NFZE.01-lower", header));
    CHECK(!pak_note_header_parse("NFZE.01-ABCDEFGHIJKLMNOPQ", header));
    CHECK(!pak_note_header_parse("NFZE.01-A.ABCDE", header));

    // The longest name still fits.
    memset(header, 0x42, sizeof(header));
    pak_note_header_describe(header, &note);
    CHECK(strlen(note.name) == (20 * 3) + 1);
}

int main (void) {
    test_add_and_delete(1);
    test_add_and_delete(4);
    test_damage();
    test_names();
    return 0;
}
