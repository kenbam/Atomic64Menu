#include <assert.h>

#include "name_match.c"

int main (void) {
    assert(name_match("Mario Kart 64", "", NULL) == NAME_MATCH_START);
    assert(name_match("Mario Kart 64", "MARIOKA", NULL) == NAME_MATCH_START);
    assert(name_match("Mario Kart 64", "KART", NULL) == NAME_MATCH_WORD);
    assert(name_match("Mario Kart 64", "KART64", NULL) == NAME_MATCH_WORD);
    assert(name_match("Mario Kart 64", "ART", NULL) == NAME_NO_MATCH);
    assert(name_match("GoldenEye 007", "EYE", NULL) == NAME_MATCH_WORD);
    assert(name_match("Mario64", "64", NULL) == NAME_MATCH_WORD);
    assert(name_match("Mario Kart 64", "KART645", NULL) == NAME_NO_MATCH);
    assert(name_match("Mario Kart 64", "ZELDA", NULL) == NAME_NO_MATCH);
    assert(name_match("", "A", NULL) == NAME_NO_MATCH);

    assert(name_match("The Legend of Zelda", "LEG", NULL) == NAME_MATCH_START);
    assert(name_match("The Legend of Zelda", "THELEG", NULL) == NAME_MATCH_START);

    assert(name_match("Aidyn Chronicles: Legend", "LE", NULL) == NAME_MATCH_WORD);

    assert(name_match("Armorines: Project S.W.A.R.M.", "SWARM", NULL) == NAME_MATCH_WORD);
    assert(name_match("Yoshi's Story", "S", NULL) == NAME_MATCH_WORD);
    assert(name_match("Milo's Lanes", "S", NULL) == NAME_NO_MATCH);
    assert(name_match("Pok\xC3\xA9mon Snap", "POKEMON", NULL) == NAME_MATCH_START);
    assert(name_match("\xC3\x9C" "ber", "UB", NULL) == NAME_MATCH_START);
    assert(name_match("na\xC3\xAF" "ve", "NAIV", NULL) == NAME_MATCH_START);

    // Cut in the middle of a character.
    assert(name_match("abc\xC3", "D", NULL) == NAME_NO_MATCH && name_match("\xC3", "A", NULL) == NAME_NO_MATCH);

    // The letters that can follow
    uint64_t next = 0;
    name_match("Mario Kart 64", "", &next);
    assert(next == (name_match_key('M') | name_match_key('K') | name_match_key('6')));
    next = 0;
    name_match("Mario Kart 64", "KART", &next);
    name_match("Pok\xC3\xA9mon", "POK", &next);
    assert(next == (name_match_key('6') | name_match_key('e')));
    next = 0;
    name_match("Mario Kart 64", "64", &next);
    name_match("Mario Kart 64", "X", &next);
    assert(next == 0);
    assert(name_match_key('9') == 1ull << 35);
    assert(name_match("\xE3\x83\x9E", "", &next) == NAME_MATCH_START && next == 0);

    assert(strcmp(name_skip_article("The New Tetris"), "New Tetris") == 0);
    assert(strcmp(name_skip_article("A Bug's Life"), "Bug's Life") == 0);
    assert(strcmp(name_skip_article("Animaniacs"), "Animaniacs") == 0);
    assert(strcmp(name_skip_article("Theme Park"), "Theme Park") == 0);

    assert(name_is_same("007: The World Is Not Enough", "007 - The World is not Enough"));
    assert(name_is_same("Pok\xC3\xA9mon Snap", "Pokemon Snap ") && name_is_same("", " "));
    assert(!name_is_same("GoldenEye", "Golden Eye") && !name_is_same("Mario", "Mario 2") && !name_is_same("Mario 2", "Mario"));
    return 0;
}
