#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "flaky_file.h"
#include "game_texts.c"

static bool card_fails = false;

bool directory_exists (char *path) {
    struct stat st;
    return !card_fails && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool file_exists (char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool file_is_missing (const char *path) {
    struct stat st;
    return !card_fails && stat(path, &st) != 0;
}

#define COUNT   (4)

/** In the order of their keys. */
enum { HOMEBREW, ALL_REGIONS, USA, OWN };

static struct {
    header_t header;
    game_t games[COUNT];
    char texts[256];
} file;

static size_t used;

static void forget (void) {
    free(games);
    games = NULL;
    game_count = 0;
    is_missing = false;
}

/** Texts are "name|text|name|text|". Numbers are in the byte order of the PC. */
static void set_game (int game, uint64_t key, const char *texts) {
    size_t size = strlen(texts);
    file.games[game] = (game_t) { .key = key, .offset = offsetof(typeof(file), texts) + used, .size = size };
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
    char *text = &file.texts[used + sizeof(checksum)];
    for (size_t i = 0; i < size; i++) {
        text[i] = texts[i] == '|' ? '\0' : texts[i];
        checksum = (checksum ^ (uint8_t)text[i]) * FNV1A_32_PRIME;
    }
    memcpy(&file.texts[used], &checksum, sizeof(checksum));
    used += sizeof(checksum) + size;
}

static void write_pack (size_t size) {
    file.header.checksum = (FNV1A_32_OFFSET_BASIS ^ file.header.flags) * FNV1A_32_PRIME;
    for (size_t i = 0; i < sizeof(file.games) / 4; i++) {
        file.header.checksum = (file.header.checksum ^ ((uint32_t *)file.games)[i]) * FNV1A_32_PRIME;
    }
    FILE *f = fopen("menu/texts.pack", "wb");
    assert(f && fwrite(&file, size, 1, f) == 1 && fclose(f) == 0);
    forget();
}

static void write_text (const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static bool reads (const char *code, uint64_t check_code, const char *name, const char *expected) {
    char text[32];
    bool found = game_text_read("", code, check_code, name, text, sizeof(text));
    return strcmp(text, expected) == 0 && found == (expected[0] != '\0');
}

static void test_pack (size_t full) {
    // Its own region, another one, and no other game
    assert(reads("NKTE", 1, "trivia.txt", "- One.\n+ Two.") && reads("NKTJ", 1, "TRIVIA.TXT", "- One.\n+ Two."));
    assert(reads("NKTE", 1, "hook.txt", "Fast.") && reads("NKTE", 1, "none.txt", "") && reads("NK2E", 1, "hook.txt", ""));
    assert(reads("NEDE", 1, "hook.txt", "Homebrew") && reads("NEDP", 1, "hook.txt", ""));
    assert(reads("", 1, "hook.txt", "") && reads("NKT", 1, "hook.txt", ""));
    // All regions, after the own one. A hack with texts of its own doesn't get those of the original.
    assert(reads("NKTE", 1, "description.txt", "All regions") && reads("NKTE", 0x1122334455667788, "hook.txt", "A hack."));
    assert(reads("NKTE", 0x1122334455667788, "trivia.txt", ""));
    assert(!game_texts_get(NULL, "hook.txt"));

    // Only whole lines
    char text[12];
    assert(game_text_read("", "NKTE", 1, "trivia.txt", text, sizeof(text)) && strcmp(text, "- One.") == 0);

    // A file that ends too early never has half a text.
    for (size_t size = 1; size < full; size++) {
        write_pack(size);
        reads("NKTE", 1, "hook.txt", "");
        assert(reads("NKTE", 1, "hook.txt", "Fast.") == (size >= file.games[USA].offset + 4 + file.games[USA].size));
    }
    // A damaged text is not shown, and neither is another one in its place.
    size_t damaged = file.games[USA].offset + 14 - offsetof(typeof(file), texts);
    file.texts[damaged]++;
    write_pack(full);
    assert(reads("NKTE", 1, "hook.txt", "") && reads("NKTE", 0x1122334455667788, "hook.txt", "A hack."));
    file.texts[damaged]--;
    write_pack(full);
    file.header.magic++;
    write_pack(full);
    assert(reads("NKTE", 1, "hook.txt", ""));
    file.header.magic--;
    write_pack(full);
    FILE *f = fopen("menu/texts.pack", "r+b");
    assert(f && fseek(f, sizeof(header_t) + 3, SEEK_SET) == 0 && fputc('x', f) == 'x' && fclose(f) == 0);
    assert(reads("NKTE", 1, "hook.txt", ""));
    write_pack(full);
}

static void test_files (void) {
    assert(system("mkdir -p menu/metadata/N/K/T/E menu/metadata/rom/1122334455667788") == 0);
    write_text("menu/metadata/N/K/T/E/hook.txt", "Mine.");
    assert(reads("NKTE", 1, "hook.txt", "Mine.") && reads("NKTE", 1, "trivia.txt", "- One.\n+ Two."));
    // An empty file is a text that the player removed.
    write_text("menu/metadata/N/K/T/E/hook.txt", "");
    assert(reads("NKTE", 1, "hook.txt", ""));
    write_text("menu/metadata/N/K/T/E/hook.txt", "- A line that fits.\n- And one that does not.\n");
    assert(reads("NKTE", 1, "hook.txt", "- A line that fits."));
    write_text("menu/metadata/rom/1122334455667788/hook.txt", "My hack.");
    assert(reads("NKTE", 0x1122334455667788, "hook.txt", "My hack."));
    unlink("menu/metadata/N/K/T/E/hook.txt");
    unlink("menu/metadata/rom/1122334455667788/hook.txt");
}

/** test_text_order.py compares the order of all places. */
static void test_flags (size_t full) {
    assert(system("mkdir -p menu/metadata/N/K/T/E") == 0);
    write_text("menu/metadata/N/K/T/E/hook.txt", "Old.");
    file.header.flags = COMES_FIRST;
    write_pack(full);
    assert(reads("NKTE", 1, "hook.txt", "Fast."));
    file.header.flags = COMES_FIRST | 2;    // One for the tools
    write_pack(full);
    assert(reads("NKTE", 1, "hook.txt", "Fast."));
    file.header.flags = 2;
    write_pack(full);
    assert(reads("NKTE", 1, "hook.txt", "Old."));
    file.header.flags = 0;
    write_pack(full);
    assert(system("rm -r menu/metadata") == 0);
}

static void test_errors (size_t full) {
    // The player's folder is looked for again when the card is back.
    card_fails = true;
    reads("NKTE", 1, "hook.txt", "Fast.");
    card_fails = false;
    assert(system("mkdir -p menu/my-texts/NKTE") == 0);
    write_text("menu/my-texts/NKTE/hook.txt", "Mine.");
    assert(reads("NKTE", 1, "hook.txt", "Mine.") && reads("NKTE", 0x1122334455667788, "hook.txt", "A hack."));
    assert(system("rm -r menu/my-texts") == 0);
    // A hack never gets the texts of its original because of one.
    for (int error = 1; error <= 5; error++) {
        forget();
        read_count = 0;
        fail_every = error;
        char text[32];
        game_text_read("", "NKTE", 0x1122334455667788, "hook.txt", text, sizeof(text));
        fail_every = 0;
        assert(strcmp(text, "") == 0 || strcmp(text, "A hack.") == 0);
    }
    // A read error is not forever.
    for (int error = 1; error <= 4; error++) {
        forget();
        read_count = 0;
        fail_every = error;
        reads("NKTE", 1, "hook.txt", "Fast.");
        fail_every = 0;
        assert(reads("NKTE", 1, "hook.txt", "Fast."));
    }
    // Without the pack
    unlink("menu/texts.pack");
    forget();
    assert(reads("NKTE", 1, "hook.txt", "") && is_missing);
    write_pack(full);
    assert(reads("NKTE", 1, "hook.txt", "Fast."));
}

int main (void) {
    char dir[] = "/tmp/menu_texts_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0 && mkdir("menu", 0700) == 0);
    file.header = (header_t) { .magic = PACK_MAGIC, .count = COUNT };
    set_game(HOMEBREW, code_key("NEDE", 'E'), "hook.txt|Homebrew|");
    set_game(ALL_REGIONS, code_key("NKT", 0), "description.txt|All regions|");
    set_game(USA, code_key("NKT", 'E'), "hook.txt|Fast.|trivia.txt|- One.\n+ Two.|");
    set_game(OWN, 0x1122334455667788, "hook.txt|A hack.|metadata.ini|[meta]|");
    size_t full = offsetof(typeof(file), texts) + used;
    write_pack(full);
    test_errors(full);
    test_pack(full);
    test_files();
    test_flags(full);
    forget();
    assert(system("rm -r menu") == 0 && rmdir(dir) == 0);
    return 0;
}
