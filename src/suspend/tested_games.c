/**
 * @file tested_games.c
 * @brief Games known to work with the panel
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

bool suspend_is_tested_game (const char game_code[4], uint8_t version) {
    for (size_t i = 0; tested_games[i].game_code[0]; i++) {
        if ((memcmp(tested_games[i].game_code, game_code, 4) == 0) && (tested_games[i].version == version)) {
            return true;
        }
    }
    return false;
}
