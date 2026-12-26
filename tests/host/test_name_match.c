#include <assert.h>

#include "name_match.c"

int main (void) {
    assert(name_match("Mario Kart 64", "") == NAME_MATCH_START);
    assert(name_match("Mario Kart 64", "MARIOKA") == NAME_MATCH_START);
    assert(name_match("Mario Kart 64", "KART") == NAME_MATCH_WORD);
    assert(name_match("Mario Kart 64", "KART64") == NAME_MATCH_WORD);
    assert(name_match("Mario Kart 64", "ART") == NAME_MATCH_INSIDE);
    assert(name_match("Mario Kart 64", "KART645") == NAME_NO_MATCH);
    assert(name_match("Mario Kart 64", "ZELDA") == NAME_NO_MATCH);
    assert(name_match("", "A") == NAME_NO_MATCH);

    assert(name_match("The Legend of Zelda", "LEG") == NAME_MATCH_START);
    assert(name_match("The Legend of Zelda", "THELEG") == NAME_MATCH_START);

    // A later word beats an earlier place inside of one.
    assert(name_match("Aidyn Chronicles: Legend", "LE") == NAME_MATCH_WORD);

    assert(name_match("Armorines: Project S.W.A.R.M.", "SWARM") == NAME_MATCH_WORD);
    assert(name_match("Yoshi's Story", "S") == NAME_MATCH_WORD);
    assert(name_match("Milo's Lanes", "S") == NAME_MATCH_INSIDE);
    assert(name_match("Pok\xC3\xA9mon Snap", "POKEMON") == NAME_MATCH_START);
    assert(name_match("\xC3\x9C" "ber", "UB") == NAME_MATCH_START);
    assert(name_match("na\xC3\xAF" "ve", "IV") == NAME_MATCH_INSIDE);

    // Cut in the middle of a character.
    assert(name_match("abc\xC3", "D") == NAME_NO_MATCH && name_match("\xC3", "A") == NAME_NO_MATCH);

    assert(strcmp(name_skip_article("The New Tetris"), "New Tetris") == 0);
    assert(strcmp(name_skip_article("A Bug's Life"), "Bug's Life") == 0);
    assert(strcmp(name_skip_article("Animaniacs"), "Animaniacs") == 0);
    assert(strcmp(name_skip_article("Theme Park"), "Theme Park") == 0);
    return 0;
}
