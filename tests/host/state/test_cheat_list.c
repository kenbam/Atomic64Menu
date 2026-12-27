#include "host.h"
#include "boot/cheats.h"
#include "menu/cheat_list.h"

static uint32_t refused;     // A code that the cheat engine doesn't take

int cheats_get_size (const uint32_t *codes, const char game_code[4]) {
    int size = 0;
    for (; codes[0] || codes[1]; codes += 2) {
        if (codes[0] == refused) {
            return -1;
        }
        size += 12;
    }
    return size;
}

size_t cheats_get_space (const char game_code[4]) {
    return game_code[1] == 'D' ? 36 : 100000;
}

static const cheat_t *find (const cheat_list_t *list, const char *name) {
    for (int i = 0; i < list->count; i++) {
        if (strcmp(list->cheats[i].name, name) == 0) {
            return &list->cheats[i];
        }
    }
    return NULL;
}

/** Checks a list from any file for sizes that don't match. */
static void check_list (cheat_list_t *list) {
    for (int i = 0; i < list->count; i++) {
        CHECK(list->cheats[i].code_count > 0 && list->cheats[i].name[0]);
        list->cheats[i].on = i < 3;
    }
    uint32_t *codes = cheat_list_build(list);
    int length = 0;
    while (codes && (codes[length] || codes[length + 1])) {
        length += 2;
    }
    CHECK(length / 2 <= cheat_list_codes_on(list));
    free(codes);
}

/** The rules for the choice, cheat by cheat: by name and codes, or by the codes if no other cheat has them, and each cheat once. */
static bool should_be_on (const cheat_list_t *list, int index, const char *ini) {
    const cheat_t *cheat = &list->cheats[index];
    char by_name[24], by_codes[24];
    snprintf(by_name, sizeof(by_name), "\n%08lx=1", (unsigned long)cheat->id);
    snprintf(by_codes, sizeof(by_codes), "\ncodes_%08lx=1", (unsigned long)cheat->codes_id);
    bool alone = true, first = true;
    for (int i = 0; i < list->count; i++) {
        const cheat_t *other = &list->cheats[i];
        alone = alone && !(other->codes_id == cheat->codes_id && other->id != cheat->id);
        first = first && !(i < index && other->id == cheat->id);
    }
    return (strstr(ini, by_name) || (alone && strstr(ini, by_codes))) && first;
}

static cheat_list_t *load_in_steps (const char *path, const char *ini, bool *has_failed) {
    cheat_loader_t *loader = cheat_loader_start(path, ini, "NSME");
    while (cheat_loader_continue(loader)) {
    }
    return cheat_loader_finish(loader, has_failed);
}

/** Both ways to load a file must give the game the same codes. Returns how many cheats are on. */
static int compare_loaders (const char *path, const char *ini) {
    bool has_failed;
    cheat_list_t *steps = load_in_steps(path, ini, &has_failed);
    cheat_list_t *list = cheat_list_load(path, "NSME", &(bool){ false });
    if (list) {
        cheat_list_load_choice(list, ini);
    }
    int on = list ? list->count_on : 0;
    CHECK(!has_failed && (steps ? steps->count_on : 0) == on);
    uint32_t *a = steps ? cheat_list_build(steps) : NULL, *b = list ? cheat_list_build(list) : NULL;
    CHECK(!a == !b);
    for (int i = 0; a; i += 2) {
        CHECK(a[i] == b[i] && a[i + 1] == b[i + 1]);
        if (a[i] == 0 && a[i + 1] == 0) {
            break;
        }
    }
    free(a);
    free(b);
    cheat_list_free(steps);
    cheat_list_free(list);
    return on;
}

/** Files with everything in them, longer than what is read at once. */
static void test_random_files (void) {
    static const char *lines[] = {
        "80%06x 00%02x Name %d\n", "80%06x 00%02x Name %d\n", ": 80%06x 00%02x Name %d\r\n", "80%06x 00%02x\n", "D0%06x 00%02x\n",
        "50%06x 00%02x\n", "8033??%02x 00%02x Broken %d\n", "88%06x 00%02x Button\n", "F1%06x 2400 (M) Must Be On\n", "# comment %x\n",
        "\n", "\r\n", "Just text %d\n",
    };
    for (int round = 0; round < 60; round++) {
        FILE *file = fopen("random.txt", "wb");
        fputs(round % 5 == 0 ? "\xEF\xBB\xBF" : "", file);
        int count = 10 << rand() % 9;
        for (int i = 0; i < count; i++) {
            fprintf(file, lines[rand() % 13], rand() % 40, rand() % 3, rand() % 5);
            if (rand() % 200 == 0) {
                fprintf(file, "80000001 0001 %0*d\n", rand() % 40000, 7);
            }
        }
        fputs(round % 2 ? "80000002 0002 Without an end" : "", file);
        fclose(file);
        remove("random.ini");
        CHECK(compare_loaders("random.txt", "random.ini") > 0 || count < 100);     // The marks in the file count
        cheat_list_t *list = cheat_list_load("random.txt", "NSME", &(bool){ false });
        for (int i = 0; list && i < list->count; i++) {
            list->cheats[i].on = rand() % (list->count / 20 + 1) == 0;
        }
        CHECK(!list || cheat_list_save_choice(list, "random.ini"));
        cheat_list_free(list);
        compare_loaders("random.txt", "random.ini");
    }
}

static void test_choices (void) {
    for (int round = 0; round < 300; round++) {
        char text[4000] = "", ini[4000] = "[cheats]\nchosen=1\n";
        size_t length = 0;
        for (int i = 0; i < 40; i++) {
            length += snprintf(text + length, sizeof(text) - length, "80100000 %04x Name %d\n\n", rand() % 12, rand() % 4);
        }
        write_file("choice.txt", text);
        cheat_list_t *list = cheat_list_load("choice.txt", "NSME", &(bool){ false });
        length = strlen(ini);
        for (int i = 0; i < 6; i++) {
            const cheat_t *cheat = &list->cheats[rand() % list->count];
            length += snprintf(ini + length, sizeof(ini) - length, rand() % 2 ? "%08lx=1\n" : "codes_%2$08lx=1\n", (unsigned long)cheat->id, (unsigned long)cheat->codes_id);
        }
        write_file("choice.ini", ini);
        bool has_failed;
        cheat_list_free(load_in_steps("choice.txt", "choice.ini", &has_failed));
        CHECK(!has_failed && file_is("choice.ini", ini));
        int on = 0;
        cheat_list_load_choice(list, "choice.ini");
        for (int i = 0; i < list->count; i++) {
            bool expected = should_be_on(list, i, ini);
            CHECK(list->cheats[i].on == expected);
            on += expected;
        }
        cheat_list_free(list);
        CHECK(compare_loaders("choice.txt", "choice.ini") == on);
    }
}

/** As large as the largest file that was seen: 27000 lines, with 100 cheats on. */
static void test_large_file (void) {
    FILE *file = fopen("large.txt", "w");
    for (int i = 0; i < 21000; i++) {
        fprintf(file, ": 80%06x %04x Cheat number %d\n", i, i & 0xFFFF, i);
    }
    fclose(file);
    cheat_list_t *list = cheat_list_load("large.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 21000);
    for (int i = 0; i < 100; i++) {
        list->cheats[i * 200].on = true;
    }
    CHECK(cheat_list_save_choice(list, "large.ini"));
    cheat_list_free(list);
    bool has_failed;
    list = load_in_steps("large.txt", "large.ini", &has_failed);
    CHECK(list && list->count == 100 && list->count_on == 100);
    uint32_t *codes = cheat_list_build(list);
    CHECK(codes && codes[198] && !codes[200] && !codes[201]);
    free(codes);
    cheat_list_free(list);
}

static void check_note (const char *text, const char *note) {
    write_file("note.txt", text);
    cheat_list_t *list = cheat_list_load("note.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 1 && strcmp(list->cheats[0].name, "Lives") == 0 && list->cheats[0].code_count == 1);
    CHECK(note ? list->note && strcmp(list->note, note) == 0 : !list->note);
    cheat_list_free(list);
    CHECK(compare_loaders("note.txt", "missing.ini") == 1);
}

static void test_notes (void) {
    #define LIVES "80100000 0001 Lives\n"
    check_note(LIVES, NULL);
    check_note("# note: Stops in level 3.\n\n" LIVES, "Stops in level 3.");
    check_note("\xEF\xBB\xBF  #Note:\tStops in level 3. \r\n" LIVES, "Stops in level 3.");
    // Only the first one, and only in front of the cheats
    check_note("# From a website\n# note:\n# note: One\n# note: Two\n" LIVES, "One");
    check_note(LIVES "# note: Too late\n", NULL);
    check_note("note: No comment\n# notes: None\n; note: None\n# note\n#\n" LIVES, NULL);
    check_note("# note: \x01\x7F \r\n" LIVES, NULL);
    // Broken letters, and one that is cut by the end of the line
    check_note("# note: \x02" "A\x1B[1m\tB\xFF\xC3 \xC3\xA9 \xE2\x82\n" LIVES, "A [1m B   \xC3\xA9");
    // As long as the file
    char *text = malloc(500100);
    strcpy(text, "# note: a");
    for (int i = 9; i < 500000; i += 2) {
        memcpy(text + i, "\xC3\xA9", 3);
    }
    strcat(text, "\n" LIVES);
    write_file("note.txt", text);
    cheat_list_t *list = cheat_list_load("note.txt", "NSME", &(bool){ false });
    CHECK(list && strlen(list->note) == 199 && list->note[198] == '\xA9');
    cheat_list_free(list);
    free(text);
    // Anything else in it
    for (int round = 0; round < 2000; round++) {
        char line[400] = "# note:";
        int length = 7;
        for (int count = rand() % 300; count > 0; count--) {
            int byte = 1 + rand() % 255;
            line[length++] = byte == '\n' ? 0xE3 : byte;
        }
        strcpy(line + length, "\n" LIVES);
        write_file("note.txt", line);
        list = cheat_list_load("note.txt", "NSME", &(bool){ false });
        CHECK(list && list->count == 1);
        for (const char *p = list->note; p && *p; p++) {
            CHECK((unsigned char)*p >= ' ' && *p != 0x7F);
        }
        CHECK(!list->note || (strlen(list->note) > 0 && strlen(list->note) <= 200));
        cheat_list_free(list);
    }
}

static void test_failures (void) {
    bool has_failed;
    CHECK(!load_in_steps("missing.txt", "a.ini", &has_failed) && !has_failed);
    CHECK(!load_in_steps("empty.txt", "a.ini", &has_failed) && !has_failed);
    CHECK(!load_in_steps("none.txt", "a.ini", &has_failed) && !has_failed);
    // Too large
    FILE *file = fopen("huge.txt", "w");
    fseek(file, 1024 * 1024 + 1, SEEK_SET);
    fputc('x', file);
    fclose(file);
    CHECK(!load_in_steps("huge.txt", "a.ini", &has_failed) && has_failed);
    // The game would start with other cheats than the chosen ones.
    CHECK(mkdir("folder.ini", 0755) == 0);
    CHECK(!load_in_steps("a.txt", "folder.ini", &has_failed) && has_failed);
    cheat_list_t *marks = cheat_list_load("a.txt", "NSME", &has_failed);
    CHECK(marks && !cheat_list_load_choice(marks, "folder.ini") && cheat_list_load_choice(marks, "missing.ini"));
    cheat_list_free(marks);

    // A name of a megabyte
    file = fopen("name.txt", "w");
    fprintf(file, "80100000 0001 ");
    for (int i = 0; i < 300000; i++) {
        fputs("\xC3\xA9", file);
    }
    fclose(file);
    cheat_list_t *list = cheat_list_load("name.txt", "NSME", &(bool){ false });
    CHECK(list && strlen(list->cheats[0].name) == 200);
    cheat_list_free(list);
    CHECK(compare_loaders("name.txt", "missing.ini") == 1);
}

int main (int argc, char **argv) {
    // Real cheat files, to look for crashes.
    if (argc > 1) {
        int cheats = 0, most = 0;
        for (int i = 1; i < argc; i++) {
            cheat_list_t *list = cheat_list_load(argv[i], "NSME", &(bool){ false });
            if (!list) {
                printf("no codes: %s\n", argv[i]);
                continue;
            }
            check_list(list);
            cheats += list->count;
            most = list->count > most ? list->count : most;
            cheat_list_free(list);
        }
        printf("%d files, %d cheats, at most %d in one file\n", argc - 1, cheats, most);
        return 0;
    }

    const char *text =
        "# comment\r\n\r\n"
        ": F1024300 2400 (M) Must Be On\r\n\r\n"
        ": F1024300 2400 Activator\r\n: DE000400 0000\r\n\r\n"
        ": EE000000 0000 Lo-res\r\n\r\n"
        ": 8933B21D 0064 With the button\r\n\r\n"
        ": D0207723 0001 A condition without a code\r\n\r\n"
        ": 8033B21D 0064 Infinite lives\r\n"
        ": 8033B21E 0065\r\n"
        "\r\n"
        ": 80207723 0001 Moon jump\r\n"
        ": 80207724 0002 Moon jump\r\n"
        "80207729 0001 On from the start\r\n"
        "\r\n"
        ": 80100000 0001\r\n"
        ": 801000XX 0001 Placeholder\r\n"
        "not a code\r\n"
        ": F1012345 0000 Invisible men\r\n"
        ": 203577BA BAAE Distortion **\r\n"
        ": 80123456 0001 All arenas (use lo-res enabler)\r\n"
        ": 8010DD90 0002 Last, without a line end";
    write_file("a.txt", text);
    cheat_list_t *list = cheat_list_load("a.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 8);
    CHECK(find(list, "Invisible men") && find(list, "Distortion") && find(list, "All arenas (use lo-res enabler)"));
    CHECK(find(list, "Infinite lives")->code_count == 2);
    CHECK(find(list, "Moon jump")->code_count == 2);
    CHECK(find(list, "On from the start")->on && !find(list, "Moon jump")->on);
    CHECK(find(list, "80100000 0001") && !find(list, "Placeholder"));
    CHECK(find(list, "Last, without a line end"));

    uint32_t *codes = cheat_list_build(list);
    uint32_t expected[] = { 0x80207729, 1, 0, 0 };
    CHECK(codes && memcmp(codes, expected, sizeof(expected)) == 0);
    free(codes);
    list->cheats[2].on = false;
    CHECK(cheat_list_build(list) == NULL);

    // The choice keeps the other settings, and doesn't touch the cheat file.
    write_file("a.ini", "virtual_pak_slot=2\n[custom_boot]\ntv_type=1\n");
    list->cheats[0].on = true;
    CHECK(cheat_list_save_choice(list, "a.ini"));
    CHECK(file_is("a.txt", text));
    char *ini = read_file("a.ini");
    CHECK(strstr(ini, "virtual_pak_slot=2") && strstr(ini, "tv_type=1") && strstr(ini, "cheats_enabled=1"));
    free(ini);
    cheat_list_free(list);

    // It survives a new order in the file, and beats the marks there.
    write_file("a.txt",
        "80207723 0001 Moon jump\n80207724 0002\n\n: 8033B21D 0064 Infinite lives\n: 8033B21E 0065\n");
    list = cheat_list_load("a.txt", "NSME", &(bool){ false });
    cheat_list_load_choice(list, "a.ini");
    CHECK(!list->cheats[0].on && list->cheats[1].on);

    // The same cheat twice in a file is on once.
    write_file("twice.txt", "80207723 0001 Moon jump\n\n80207723 0001 Moon jump\n");
    cheat_list_t *twice = cheat_list_load("twice.txt", "NSME", &(bool){ false });
    CHECK(cheat_list_save_choice(twice, "twice.ini"));
    cheat_list_load_choice(twice, "twice.ini");
    CHECK(twice->cheats[0].on && !twice->cheats[1].on);
    cheat_list_free(twice);

    // A cheat with a corrected name stays on, unless another one has the same codes. With other codes it is off.
    write_file("names.txt", "80100000 0001 Infinate Lifes\n80100001 0001\n\n80100002 0001 Jump\n\n80100003 0001 Speed\n\n: 80100004 0001 Off\n");
    cheat_list_t *names = cheat_list_load("names.txt", "NSME", &(bool){ false });
    for (int i = 0; i < 3; i++) {
        names->cheats[i].on = true;
    }
    CHECK(cheat_list_save_choice(names, "names.ini"));
    cheat_list_free(names);
    write_file("names.txt", "80100000 0001 Infinite Lives\n80100001 0001\n\n80100002 0001 Jump High\n\n80100002 0001 Jump Higher\n\n"
        "80100003 0002 Speed\n\n80100004 0001 Still off\n");
    names = cheat_list_load("names.txt", "NSME", &(bool){ false });
    cheat_list_load_choice(names, "names.ini");
    CHECK(names->count == 5 && names->cheats[0].on);
    for (int i = 1; i < 5; i++) {
        CHECK(!names->cheats[i].on);
    }
    cheat_list_free(names);
    // The name decides between two with the same codes
    write_file("names.txt", "80100002 0001 Jump Higher\n\n80100002 0001 Jump\n");
    names = cheat_list_load("names.txt", "NSME", &(bool){ false });
    cheat_list_load_choice(names, "names.ini");
    CHECK(!names->cheats[0].on && names->cheats[1].on);
    cheat_list_free(names);

    // A choice from before that has no codes in it
    char *choice = read_file("names.ini");
    CHECK(strstr(choice, "chosen=3"));
    for (char *codes_key; (codes_key = strstr(choice, "codes_"));) {
        memcpy(codes_key, "other_", 6);
    }
    write_file("names.ini", choice);
    free(choice);
    names = cheat_list_load("names.txt", "NSME", &(bool){ false });
    cheat_list_load_choice(names, "names.ini");
    CHECK(!names->cheats[0].on && names->cheats[1].on);
    cheat_list_free(names);

    // It got them when it was loaded, so the cheat stays on with a new name. Of two that are the same, the first one is on
    write_file("names.txt", "80100002 0001 Leap\n\n80100002 0001 Leap\n\n80100000 0001 Infinate Lifes\n80100001 0001\n");
    names = cheat_list_load("names.txt", "NSME", &(bool){ false });
    cheat_list_load_choice(names, "names.ini");
    CHECK(names->cheats[0].on && !names->cheats[1].on && names->cheats[2].on);
    cheat_list_free(names);

    // All off is a choice too.
    list->cheats[1].on = false;
    CHECK(cheat_list_save_choice(list, "a.ini"));
    list->cheats[0].on = true;
    cheat_list_load_choice(list, "a.ini");
    CHECK(cheat_list_codes_on(list) == 0);
    ini = read_file("a.ini");
    CHECK(strstr(ini, "cheats_enabled=0"));
    free(ini);

    // A game without an INI file gets one. An unreadable one is left alone.
    list->cheats[0].on = true;
    CHECK(cheat_list_save_choice(list, "new.ini"));
    list->cheats[0].on = false;
    cheat_list_load_choice(list, "new.ini");
    CHECK(list->cheats[0].on);
    write_file("broken.ini", "virtual_pak_slot=2\n");
    break_file("broken.ini");
    CHECK(!cheat_list_save_choice(list, "broken.ini"));
    CHECK(file_is_broken("broken.ini"));
    cheat_list_free(list);

    // One code that can't be used makes the whole cheat unusable, up to the next name or empty line.
    write_file("broken.txt",
        "\xEF\xBB\xBF" "80100000 0001 After a byte order mark\n\n"
        "D033B1?? 0020 Placeholder in the condition\n8033B177 0064\n\n"
        "80100001 0001 Broken later\n8010000X 0002\n80100003 0003\n80100004 0004 Next name\n\n"
        "80100005 006 Short value\n80100006 0001\n\n"
        "801000077 0001 Long address\n80100008 0001\n\n"
        "80100009 0001 Before stars\n********\n8010000A 0001 Before zeros\n00000000 0000\n\n"
        "5000AC01 0000 Repeater without a code\n\n"
        "50000402 0000 Repeater\n8010000A 0001\n\n"
        "D010000B 0001 Repeater at the end\n8010000B 0002\n50000402 0000\n\n"
        "Decade 12\n8010000C 0001 After a text\n");
    list = cheat_list_load("broken.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 6);
    CHECK(find(list, "After a byte order mark") && find(list, "Next name") && find(list, "Repeater") && find(list, "Before stars") && find(list, "Before zeros") && find(list, "After a text"));
    CHECK(find(list, "Next name")->code_count == 1);
    cheat_list_free(list);

    // Enabler codes in a cheat are not for the cheat engine.
    write_file("mixed.txt",
        "F1096820 2400 Notebook\nFF000220 0000\n811F05AA FFFF\nEE000000 0000\nD01F05AB 0001\n801F05AC 0002\n\n"
        "D0100000 0001 Condition for an enabler\nFF000220 0000\n80100001 0001\n");
    list = cheat_list_load("mixed.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 1);
    codes = cheat_list_build(list);
    uint32_t mixed[] = { 0x811F05AA, 0xFFFF, 0xD01F05AB, 1, 0x801F05AC, 2, 0, 0 };
    CHECK(codes && memcmp(codes, mixed, sizeof(mixed)) == 0);
    free(codes);

    cheat_list_free(list);

    // All of a cheat stays off if the engine can't take one of its codes.
    refused = 0x801F05AC;
    list = cheat_list_load("mixed.txt", "NSME", &(bool){ false });
    CHECK(list->count == 1 && list->cheats[0].size < 0 && !list->cheats[0].on && !cheat_list_fits(list, &list->cheats[0]));
    CHECK(cheat_list_build(list) == NULL && list->left_out == NULL);
    refused = 0;
    cheat_list_free(list);

    // What doesn't fit stays off as a whole, the first ones win. Smaller ones after it can still be on.
    write_file("space.txt", "80100000 0001 One\n\n80100001 0001 Two and three\n80100002 0001\n80100003 0001\n\n80100004 0001 Four\n\n: 80100005 0001 Five\n\n: 80100006 0001 Six\n");
    list = cheat_list_load("space.txt", "NDOE", &(bool){ false });
    CHECK(list->cheats[0].on && !list->cheats[1].on && list->cheats[2].on && strcmp(list->left_out, "Two and three") == 0 && list->left_out_count == 1);
    CHECK(cheat_list_fits(list, &list->cheats[3]) && !cheat_list_fits(list, &list->cheats[1]));
    list->cheats[3].on = true;
    CHECK(cheat_list_fits(list, &list->cheats[3]) && !cheat_list_fits(list, &list->cheats[4]));
    CHECK(cheat_list_save_choice(list, "space.ini"));
    codes = cheat_list_build(list);
    uint32_t fitting[] = { 0x80100000, 1, 0x80100004, 1, 0x80100005, 1, 0, 0 };
    CHECK(codes && memcmp(codes, fitting, sizeof(fitting)) == 0);
    free(codes);
    // With more space all of them are on, and too many again in a game with less
    cheat_list_free(list);
    list = cheat_list_load("space.txt", "NSME", &(bool){ false });
    CHECK(list->cheats[1].on && !list->left_out);
    list->cheats[4].on = true;
    CHECK(cheat_list_save_choice(list, "space.ini"));
    cheat_list_free(list);
    list = cheat_list_load("space.txt", "NDOE", &(bool){ false });
    cheat_list_load_choice(list, "space.ini");
    CHECK(list->cheats[0].on && !list->cheats[1].on && list->cheats[2].on && list->cheats[4].on && strcmp(list->left_out, "Two and three") == 0);
    cheat_list_free(list);

    // When the card is full, the cheat is on, and the key with the codes is not tried again
    write_file("full.txt", "80100002 0001 Jump\n");
    list = cheat_list_load("full.txt", "NSME", &(bool){ false });
    CHECK(cheat_list_save_choice(list, "full.ini"));
    char *full = read_file("full.ini");
    memcpy(strstr(full, "codes_"), "other_", 6);
    write_file("full.ini", full);
    fill_card("full.ini");
    for (int i = 0; i < 2; i++) {
        list->cheats[0].on = false;
        cheat_list_load_choice(list, "full.ini");      // The second time there is space again
        CHECK(list->cheats[0].on && file_is("full.ini", full));
    }
    free(full);
    cheat_list_free(list);

    CHECK(cheat_list_load("missing.txt", "NSME", &(bool){ false }) == NULL);
    write_file("empty.txt", "");
    CHECK(cheat_list_load("empty.txt", "NSME", &(bool){ false }) == NULL);
    write_file("enabler.txt", "F1024300 2400 Must be on\n");
    CHECK(cheat_list_load("enabler.txt", "NSME", &(bool){ false }) == NULL);
    write_file("none.txt", "# nothing here\n\n");
    CHECK(cheat_list_load("none.txt", "NSME", &(bool){ false }) == NULL);

    // The only copy is a leftover of a save that was cut off.
    write_file("left.txt.tmp", "80207723 0001 Moon jump\n");
    list = cheat_list_load("left.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 1);
    cheat_list_free(list);

    // A screen that is left can stop at any step, and nothing leaks.
    bool more = true;
    for (int steps = 0; more; steps++) {
        cheat_loader_t *loader = cheat_loader_start("a.txt", "a.ini", "NSME");
        more = true;
        for (int i = 0; i < steps && more; i++) {
            more = cheat_loader_continue(loader);
        }
        if (more) {
            cheat_loader_free(loader);
        } else {
            CHECK(steps >= 4);
            bool has_failed = true;
            list = cheat_loader_finish(loader, &has_failed);
            CHECK(!has_failed);
            cheat_list_free(list);
        }
    }
    srand(1);
    test_random_files();
    test_choices();
    test_large_file();
    test_notes();
    test_failures();
    return 0;
}
