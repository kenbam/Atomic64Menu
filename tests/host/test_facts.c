#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "menu/facts.c"
#include "menu/name_match.c"

static const char *const text =
    "- The first one has seven words here.\n"
    "- Rare made it.\r\n"
    "\n"
    "  * Mario was cut late, and nobody at the studio ever said why, although they were asked about it in nearly every interview since. \n"
    "No dash";

static void check(const char *from, unsigned int turn, float seconds, size_t length, const char *title, const char *expected) {
    char fact[FACT_LENGTH];
    bool found = facts_pick(from, turn, seconds, length, title, fact);
    assert(found == (expected != NULL));
    assert(strcmp(fact, expected ? expected : "") == 0);
}

static void test_turns(void) {
    check(text, 0, 60, 200, NULL, "The first one has seven words here.");
    check(text, 1, 60, 200, NULL, "Rare made it.");
    check(text, 3, 60, 200, NULL, "No dash");
    check(text, 4, 60, 200, NULL, "The first one has seven words here.");
    // Never the same twice in a row
    char last[FACT_LENGTH] = "", fact[FACT_LENGTH];
    for (int turn = 0; turn < 50; turn++) {
        assert(facts_pick(text, turn, 60, FACT_LENGTH, NULL, fact));
        assert(strcmp(fact, last) != 0);
        strcpy(last, fact);
    }
    // Also if only some of them fit
    for (int turn = 0; turn < 50; turn++) {
        assert(facts_pick(text, turn, 4, 40, NULL, fact));
        assert(strcmp(fact, last) != 0);
        strcpy(last, fact);
    }
}

static void test_short_times(void) {
    assert(facts_get_seconds("") < 1.0f);
    assert(facts_get_seconds("one  two") > 1.29f && facts_get_seconds("one  two") < 1.31f);
    check(text, 0, 2.0f, 200, NULL, "Rare made it.");   // The next one that can be read in that time
    check(text, 2, 60, 40, NULL, "No dash");            // The long one has no room
    check(text, 3, 60, 40, NULL, "The first one has seven words here.");
    check(text, 0, 1.0f, 200, NULL, NULL);
}

static void test_title(void) {
    // Only the clues, and never one with the name in it
    check(text, 0, 60, 200, "Super Mario 64", NULL);
    check("- One\n? Mario runs\n? It began in a cave\n", 0, 60, 200, "Super Mario 64", "It began in a cave");
    check("? In the 64 best of the world", 0, 60, 200, "Super Mario 64: The World", "In the 64 best of the world");
    check("? MARIO!", 0, 60, 200, "Super Mario 64", NULL);
    check("? Two beetles", 0, 60, 200, "Beetle Adventure Racing!", NULL);
    check("? An Olympic year", 0, 60, 200, "Olympics", NULL);
}

/** Clues that must be shown, and clues that give the game away. */
static void test_names(void) {
    static const struct { const char *title, *clue; bool is_named; } table[] = {
        { "Yoshi's Story", "The studio's first game with a babysitter's job", false },
        { "Yoshi's Story", "Yoshis eat fruit", true },
        { "The World Is Not Enough", "It is not on the disc with all the new films", false },
        { "The World Is Not Enough", "Enough said", true },
        { "Quake II", "Part 2 of a series, on 3 cartridges", false },
        { "Resident Evil 2", "2 discs became 1 cartridge", false },
        { "GoldenEye 007", "They called it Golden Eye after a house", true },
        { "GoldenEye 007", "A golden gun and an eye for detail", false },
        { "Star Fox 64", "StarFox came with a Rumble Pak", true },
        { "Micro Machines 64 Turbo", "MicroMachines on a breakfast table", true },
        { "Pok\xC3\xA9mon Snap", "A pokemon sat on the camera", true },
        { "Pokemon Snap", "POK\xC3\x89MON!", true },
        { "F-Zero X", "Thirty cars and a fire at the finish", false },
        { "All-Star Baseball 99", "All of the parks from a new season", false },
        { "Aidyn Chronicles", "A chronicle of delays", true },
    };
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (names_game(table[i].clue, table[i].title) != table[i].is_named) {
            printf("%s: %s\n", table[i].title, table[i].clue);
            assert(false);
        }
    }
    // Words that don't fit are cut
    char longest[FACT_LENGTH];
    memset(longest, 'a', sizeof(longest) - 1);
    longest[sizeof(longest) - 1] = '\0';
    assert(names_game(longest, longest) && !names_game("b", longest));
}

static void check_lines(const char *fact, int longest, const char *expected) {
    char text[FACT_LENGTH];
    strcpy(text, fact);
    facts_break_lines(text, longest);
    assert(strcmp(text, expected) == 0);
}

static void test_lines(void) {
    check_lines("", 20, "");
    check_lines("Short", 20, "Short");
    check_lines("One of your targets is the Eiffel Tower. Somebody has put a laser in it.", 60, "One of your targets is the Eiffel\nTower. Somebody has put a laser in it.");
    check_lines("aaa bbb ccc ddd", 11, "aaa bbb\nccc ddd");
    check_lines("aaaaaaaaaaaa b", 5, "aaaaaaaaaaaa\nb");
    check_lines("\xC3\xA9\xC3\xA9\xC3\xA9 aaa", 7, "\xC3\xA9\xC3\xA9\xC3\xA9 aaa");
    for (unsigned int seed = 0; seed < 20000; seed++) {
        srand(seed);
        char text[FACT_LENGTH], broken[FACT_LENGTH];
        int length = rand() % 160;
        for (int i = 0; i < length; i++) {
            text[i] = rand() % 6 ? 'a' : ' ';
        }
        text[length] = '\0';
        strcpy(broken, text);
        facts_break_lines(broken, 1 + (rand() % 60));
        for (int i = 0; i <= length; i++) {
            assert(broken[i] == text[i] || (broken[i] == '\n' && text[i] == ' '));
        }
    }
}

static void test_marks(void) {
    for (int turn = 0; turn < 4; turn++) {
        check("+ The butler did it\n? A clue\n+ And the maid", turn, 60, 200, NULL, "A clue");
    }
    check("+ The butler did it", 0, 60, 200, NULL, NULL);
    check("+", 0, 60, 200, NULL, NULL);
    check("?\n? ", 0, 60, 200, "", NULL);
    char all[] = "\x01Trivia\n+ The butler\n? A clue? + b\n- One\n+";
    facts_hide_marks(all);
    assert(strcmp(all, "\x01Trivia\n- The butler\n- A clue? + b\n- One\n+") == 0);
    char none[] = "";
    facts_hide_marks(none);
}

static void test_bad_files(void) {
    check("", 5, 60, 200, NULL, NULL);
    check("\n \r\n - \n*", 0, 60, 200, NULL, NULL);
    check("\x01\x02\nGood", 0, 60, 200, NULL, "Good");
    check("Cut \xC3\nPok\xC3\xA9mon\n\xFF", 0, 60, 200, NULL, "Pok\xC3\xA9mon");
    // A file that did not fit loses its last line
    char *full = malloc(FACTS_TEXT_LENGTH);
    memset(full, 'a', FACTS_TEXT_LENGTH - 1);
    full[FACTS_TEXT_LENGTH - 1] = '\0';
    memcpy(full, "Whole\n", 6);
    for (int turn = 0; turn < 3; turn++) {
        check(full, turn, 60, FACT_LENGTH, NULL, "Whole");
    }
    // Anything at all
    for (unsigned int seed = 0; seed < 20000; seed++) {
        srand(seed);
        int length = rand() % 300;
        for (int i = 0; i < length; i++) {
            full[i] = "\n\r\t ?+a\xC3\xA9\xF0\x80"[rand() % 11];
        }
        full[length] = '\0';
        char fact[FACT_LENGTH];
        facts_pick(full, rand(), 60, FACT_LENGTH, seed & 1 ? "a" : NULL, fact);
        assert(strlen(fact) < FACT_LENGTH);
    }
    free(full);
}

int main(void) {
    test_turns();
    test_short_times();
    test_title();
    test_names();
    test_lines();
    test_marks();
    test_bad_files();
    return 0;
}
