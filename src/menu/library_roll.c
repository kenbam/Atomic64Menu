/**
 * @file library_roll.c
 * @brief A random game of the whole library, over the file list
 * @ingroup menu
 */

#include "browser_grid.h"
#include "cover_pack.h"
#include "library_check.h"
#include "library_index.h"
#include "library_roll.h"
#include "look.h"
#include "random_game.h"
#include "sound.h"
#include "ui_clock.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "utils/fs.h"
#include "views/views.h"

#define ROLL_STEPS      (12)
#define TRIES           (8)     // Not all games may be checked yet
#define GAMES_PER_FRAME (100)   // Up to 7 ms on the console
#define WIDTH           (460)
#define HEIGHT          (212)
#define X0              (DISPLAY_CENTER_X - (WIDTH / 2) + 20)
#define X1              (DISPLAY_CENTER_X + (WIDTH / 2) - 20)
#define Y0              (DISPLAY_CENTER_Y - (HEIGHT / 2) + 18)
#define TEXT_X          (X0 + COVER_PACK_WIDTH + 18)
#define LINE_HEIGHT     (19)

static bool is_open;
static int game = -1;
static int passing;             // The title that is shown while it rolls
static int steps;               // Titles until the game
static uint32_t next_at;
static surface_t *cover;
static enum { OPEN_COVERS, CHOOSE, CHECK, LOAD_COVER, READY } job;     // One per frame, so that the titles roll evenly
static int tries;

static bool get_path(menu_t *menu, int row, char *path, size_t size) {
    const library_game_t *info = library_index_get(row);
    if (info->best != row || info->suggest == 0 || library_check_is_missing(row)) {
        return false;
    }
    library_index_get_path(row, menu->storage_prefix, path, size);
    return true;
}

static void roll(void) {
    random_game_cancel();
    job = job == OPEN_COVERS ? OPEN_COVERS : CHOOSE;
    tries = 0;
    steps = ROLL_STEPS;
    passing = random_number(library_index_count());
    next_at = ui_clock_ticks() + 1;
    sound_play_effect(SFX_CURSOR);
}

/** The next part of the work. The titles don't stop before it is done. */
static void work(menu_t *menu) {
    char path[512];
    if (job > CHOOSE && !get_path(menu, game, path, sizeof(path))) {
        job = CHOOSE;   // The check in the background has just found that it is missing
        return;
    }
    switch (job) {
        case OPEN_COVERS:
            cover_pack_open(menu->storage_prefix);
            job = CHOOSE;
            break;
        case CHOOSE: {
            int chosen = random_game_choose_part(menu, library_index_count(), get_path, game, GAMES_PER_FRAME);
            if (chosen == RANDOM_GAME_BUSY) {
                break;
            }
            game = chosen;
            job = CHECK;
            if (game < 0) {
                library_roll_close();
            }
            break;
        }
        case CHECK:
            job = file_is_missing(path) && ++tries < TRIES ? CHOOSE : LOAD_COVER;
            break;
        case LOAD_COVER:
            browser_grid_cover_free(cover);
            cover = cover_pack_load(path);
            job = !cover && cover_pack_is_waiting() ? LOAD_COVER : READY;
            break;
        case READY:
            break;
    }
}

void library_roll_open(menu_t *menu) {
    job = OPEN_COVERS;
    roll();
    is_open = true;
}

void library_roll_close(void) {
    is_open = false;
    random_game_cancel();
    browser_grid_cover_free(cover);
    cover = NULL;
}

bool library_roll_process(menu_t *menu) {
    if (!is_open) {
        return false;
    }
    if (menu->actions.back || menu->actions.settings) {
        library_roll_close();
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.lz_context) {
        roll();
    } else if (menu->actions.enter && steps == 0) {
        library_roll_close();
        discover_open_game(menu, game);
    } else if (menu->actions.enter && job == READY) {
        steps = 0;
    } else if (job != READY) {
        work(menu);
    } else if (steps > 0 && (int32_t)(ui_clock_ticks() - next_at) >= 0) {
        steps--;
        next_at = ui_clock_ticks() + (steps > 4 ? 1 : 6 - steps);
        passing = random_number(library_index_count());
        sound_play_effect(SFX_CURSOR);
    }
    return true;
}

static void draw_text(menu_font_style_t style, int x, int y, int height, const char *text) {
    char *escaped = ui_components_text_escape(text);
    if (escaped) {
        text = escaped;
    }
    canvas_text(&(rdpq_textparms_t) {
        .style_id = style, .width = X1 - x, .height = height, .wrap = WRAP_WORD, .line_spacing = TEXT_OFFSET_VERTICAL,
    }, x, y, text, strlen(text));
    free(escaped);
}

void library_roll_draw(void) {
    if (!is_open) {
        return;
    }
    const library_game_t *info = library_index_get(steps > 0 ? passing : game);
    ui_components_dialog_draw(WIDTH, HEIGHT);
    canvas_fill(X0, Y0, X0 + COVER_PACK_WIDTH, Y0 + COVER_PACK_HEIGHT, RGBA32(0x00, 0x00, 0x00, 0xFF));
    draw_text(STL_YELLOW, TEXT_X, Y0, 3 * LINE_HEIGHT, library_index_text(info->title));

    if (steps == 0) {
        if (cover) {
            cover_pack_wait(cover);
            canvas_image(cover, X0 + ((COVER_PACK_WIDTH - cover->width) / 2), Y0 + ((COVER_PACK_HEIGHT - cover->height) / 2), NULL);
        }
        char facts[64] = "";
        int length = 0;
        if (info->players_max > info->players_min) {
            length = snprintf(facts, sizeof(facts), "%d-%d players", info->players_min, info->players_max);
        } else if (info->players_max > 0) {
            length = snprintf(facts, sizeof(facts), "%d player%s", info->players_max, info->players_max > 1 ? "s" : "");
        }
        if (info->year > 0) {
            snprintf(facts + length, sizeof(facts) - length, "%s%d", length > 0 ? ", " : "", info->year);
        }
        canvas_line(STL_GRAY, ALIGN_LEFT, TEXT_X, Y0 + COVER_PACK_HEIGHT - LINE_HEIGHT, X1 - TEXT_X, facts, NULL);
        draw_text(STL_DEFAULT, X0, Y0 + COVER_PACK_HEIGHT + 10, 2 * LINE_HEIGHT, library_index_text(info->hook));
    }
    static const char *keys = "A: Open    L: Another one    B: Cancel";
    if (look_is_active()) {
        look_draw_keys(keys, X0, DISPLAY_CENTER_Y + (HEIGHT / 2) - 28, X1 - X0, false);
        return;
    }
    canvas_line(STL_DEFAULT, ALIGN_CENTER, X0, DISPLAY_CENTER_Y + (HEIGHT / 2) - 28, X1 - X0, keys, NULL);
}
