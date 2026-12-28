/**
 * @file tested_games.c
 * @brief Games known to work with the panel, and those that can't
 * @ingroup suspend
 */

#include <stddef.h>
#include <string.h>

#include "tested_games.h"

typedef struct {
    char game_code[5];
    uint8_t version;
} tested_game_t;

// Only games that ran on a console, not just in the emulator. candidates.txt has those to try next.
static const tested_game_t tested_games[] = {
    { "", 0 },
};

// See .claude/skills/in-game-panel for what a game has to pass, in the emulator and then on a console.
static const tested_game_t suspendable_games[] = {
    { "NSME", 0 },    // Super Mario 64 (USA)
    { "", 0 },
};

// Without the region, which is the last letter. They write over the code of the panel, or don't start with it.
static const char impossible_games[][4] = {
    "NPD",  // Perfect Dark
    "NQ8",  // NFL Quarterback Club 98
    "NBS",  // All-Star Baseball 99
    "NIJ",  // Indiana Jones and the Infernal Machine
};

bool suspend_is_impossible_game (const char game_code[4]) {
    for (size_t i = 0; i < (sizeof(impossible_games) / sizeof(impossible_games[0])); i++) {
        if (memcmp(impossible_games[i], game_code, 3) == 0) {
            return true;
        }
    }
    return false;
}

static bool is_listed (const tested_game_t *games, const char game_code[4], uint8_t version) {
    for (; games->game_code[0]; games++) {
        if ((memcmp(games->game_code, game_code, 4) == 0) && (games->version == version)) {
            return true;
        }
    }
    return false;
}

bool suspend_is_tested_game (const char game_code[4], uint8_t version) {
    return is_listed(tested_games, game_code, version);
}

bool suspend_is_suspendable_game (const char game_code[4], uint8_t version) {
#ifdef SUSPEND_ANY_GAME
    return true;
#endif
    return is_listed(suspendable_games, game_code, version);
}
