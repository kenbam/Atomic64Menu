/**
 * @file screensaver_attract.c
 * @brief Shows games from the library as boxes that turn in space, with a video of the game on the back
 * @ingroup menu
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "clip_player.h"
#include "cover_pack.h"
#include "discover_shelves.h"
#include "facts.h"
#include "fonts.h"
#include "game_texts.h"
#include "game_type.h"
#include "library_check.h"
#include "library_index.h"
#include "menu_files.h"
#include "path.h"
#include "rom_info.h"
#include "rom_metadata.h"
#include "screensaver_attract.h"
#include "screensaver_random.h"
#include "sound.h"
#include "time_text.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define GAME_SECONDS        (17.0f)
#define FLY_SECONDS         (1.1f)
#define RETRY_SECONDS       (1.0f)      /**< After no game was found */
#define TURN_SECONDS        (1.0f)
#define BACK_START          (5.5f)      /**< When the box turns to its back */
#define BACK_END            (14.0f)
#define CLIP_OPEN           (4.6f)      /**< It starts to play 1.2 seconds later */
#define ARRIVED             (1.2f)      /**< The box and all of the text are there */
#define GAMES_PER_QUESTION  (3)
#define QUESTION_LONGEST    (12.0f)     /**< To read it */
#define QUESTION_LENGTH     (150)
#define QUESTION_LINE       (54)      /**< Up to three of them */
#define THINK_SECONDS       (3.0f)
#define ANSWER_SECONDS      (1.1f)      /**< The box turns around once and has its cover */
#define UNKNOWN_WIDTH       (1.38f)     /**< Of a box before the answer */
#define UNKNOWN_HEIGHT      (0.97f)
#define UNKNOWN_COLOR       RGBA32(0x50, 0x58, 0x68, 0xFF)
#define MARK_RADIUS         (0.15f)     /**< Of the question mark */
#define MARK_LINE           (0.045f)    /**< Half as wide as its line */
#define MARK_Y              (-0.13f)
#define TEXT_START          (0.6f)
#define TEXT_SECONDS        (0.6f)      /**< Until all of the text can be seen */
#define TEXT_WIDTH          (VISIBLE_AREA_WIDTH)
#define TEXT_HEIGHT         (96)
#define TEXT_Y              (366)

#define CAMERA_DISTANCE     (4.0f)
#define CAMERA_ZOOM         (1060.0f)
#define HORIZON_Y           (170.0f)    /**< On the screen, also the middle of the box */
#define PIXELS_PER_UNIT     (100.0f)    /**< Of a cover */
#define BOX_DEPTH           (0.24f)
#define FLOOR_GAP           (0.05f)
#define CELL_WIDTH          (32)        /**< Texels that fit in the texture memory in one go */
#define CELL_HEIGHT         (40)
#define CELLS_MAX           (6)

#define STARS               (90)
#define STAR_SPEED          (0.16f)
#define RECENT_GAMES        (16)        /**< Not shown again */
#define PICK_ATTEMPTS       (8)

typedef struct {
    float x, y, z;
} vec3_t;

/** As TRIFMT_SHADE_TEX wants it. */
typedef struct {
    float x, y;
    float r, g, b, a;       // The alpha is the shine
    float s, t, inv_w;
} vertex_t;

static struct {
    float time;
    float clock;            // As time, but it doesn't wait for the answer
    float asking;           // Seconds since the box arrived without its cover
    float answer_at;        // In the same seconds, or 0 if there is no question
    const library_game_t *may_ask;  // Its clue is read a frame after the cover
    rdpq_paragraph_t *question;
    bool is_american;       // Their boxes have a red strip
    float leaving;          // Seconds since the box started to fly away, or 0
    float side;             // Where the box comes from, 1 or -1
    bool wants_next;
    bool clip_opened;
    path_t *path;
    bool is_disk;
    uint64_t check_code;
    rdpq_paragraph_t *text;
    surface_t *cover;           // From the pack
    component_boxart_t *boxart; // Or else from its own file
    color_t color;          // Of the sides of the box
    bool color_known;
} game;

static uint64_t recent[RECENT_GAMES];
static int recent_next = 0;
static vec3_t stars[STARS];
static sprite_t *button = NULL;
static int games_until_question = 1;

/* The games */

static void free_cover(void *cover) {
    surface_free(cover);
    free(cover);
}

static void free_game(void) {
    clip_player_close();
    path_free(game.path);
    if (game.text) {
        rdpq_paragraph_free(game.text);
    }
    if (game.question) {
        rdpq_paragraph_free(game.question);
    }
    if (game.cover) {
        cover_pack_wait(game.cover);
        // The RDP may still draw from it.
        rdpq_call_deferred(free_cover, game.cover);
    }
    ui_components_boxart_free(game.boxart);
    memset(&game, 0, sizeof(game));
}

static void add_text(int style, const char *text) {
    rdpq_paragraph_builder_style(style);
    rdpq_paragraph_builder_span(text, strlen(text));
}

static void add_lines(int style, const char *text) {
    while (*text) {
        size_t length = strcspn(text, "\n");
        rdpq_paragraph_builder_newline();
        rdpq_paragraph_builder_style(style);
        rdpq_paragraph_builder_span(text, length);
        text += length + (text[length] == '\n');
    }
}

static void begin_text(void) {
    // The builder keeps the address.
    static const rdpq_textparms_t parms = { .width = TEXT_WIDTH, .height = TEXT_HEIGHT, .align = ALIGN_CENTER, .wrap = WRAP_WORD };
    rdpq_paragraph_builder_begin(&parms, FNT_DEFAULT, NULL);
}

static bool fits_in_line(const char *text) {
    begin_text();
    add_text(STL_DEFAULT, text);
    rdpq_paragraph_t *paragraph = rdpq_paragraph_builder_end();
    bool fits = paragraph->nlines <= 1;
    rdpq_paragraph_free(paragraph);
    return fits;
}

static void add_detail(char *details, size_t size, const char *text) {
    size_t length = strlen(details);
    snprintf(details + length, size - length, "%s%s", length && text[0] ? "  ·  " : "", text);
}

/** `played` is how many seconds, to say so instead of the number of players. */
static void make_text(const char *title, const char *hook, int year, const char *genres, int players_min, int players_max, uint32_t played) {
    char details[160], kinds[96], released[8] = "", players[48] = "";
    snprintf(kinds, sizeof(kinds), "%s", genres);
    if (year > 0) {
        snprintf(released, sizeof(released), "%d", year);
    }
    if (played >= DISCOVER_PLAYED_SECONDS) {
        char duration[24];
        time_text_duration(played, duration, sizeof(duration));
        snprintf(players, sizeof(players), "You played it for %s", duration);
    } else if (players_max > 0 && players_min > 0 && players_min != players_max) {
        snprintf(players, sizeof(players), "%d-%d players", players_min, players_max);
    } else if (players_max > 0) {
        snprintf(players, sizeof(players), "%d player%s", players_max, players_max > 1 ? "s" : "");
    }
    for (;;) {
        details[0] = '\0';
        add_detail(details, sizeof(details), released);
        add_detail(details, sizeof(details), kinds);
        add_detail(details, sizeof(details), players);
        if (!kinds[0] || fits_in_line(details)) {
            break;
        }
        // Without the last genre
        char *comma = strrchr(kinds, ',');
        *(comma ? comma : kinds) = '\0';
    }

    begin_text();
    add_text(STL_YELLOW, title);
    if (details[0]) {
        add_lines(STL_BLUE, details);
    }
    add_lines(STL_DEFAULT, hook);
    game.text = rdpq_paragraph_builder_end();
}

/** A fact that doesn't name the game, and the box shows what it is after a while. */
static void ask(menu_t *menu, const library_game_t *info) {
    if (--games_until_question > 0 || !(game.cover || game.boxart)) {
        return;
    }
    char *text = malloc(FACTS_TEXT_LENGTH);
    char fact[FACT_LENGTH];
    if (text && game_text_read(menu->storage_prefix, info->game_code, info->check_code, "trivia.txt", text, FACTS_TEXT_LENGTH)
        && facts_pick(text, random_int(100), QUESTION_LONGEST, QUESTION_LENGTH, library_index_text(info->title), fact)) {
        begin_text();
        add_text(STL_YELLOW, "Which game is this?");
        game.answer_at = facts_get_seconds(fact) + THINK_SECONDS;
        facts_break_lines(fact, QUESTION_LINE);
        add_lines(STL_DEFAULT, fact);
        game.question = rdpq_paragraph_builder_end();

        // The answer keeps the clue, to see how it fits.
        const playtime_entry_t *played = playtime_get_if_cached(&menu->playtime, path_get(game.path));
        rdpq_paragraph_free(game.text);
        make_text(library_index_text(info->title), fact, info->year, library_index_text(info->genres), info->players_min, info->players_max,
            played ? played->total_seconds : 0);
        games_until_question = GAMES_PER_QUESTION;
        game.is_american = info->game_code[3] == 'E';
    }
    free(text);
}

static bool was_recent(const char *path) {
    uint64_t key = path_make_key(path);
    for (int i = 0; i < RECENT_GAMES; i++) {
        if (recent[i] == key) {
            return true;
        }
    }
    return false;
}

static void load_library_game(menu_t *menu, const library_game_t *info) {
    game.path = path_init(menu->storage_prefix, "/");
    path_push(game.path, library_index_text(info->path));
    game.is_disk = info->is_disk;
    game.check_code = info->check_code;
    make_text(library_index_text(info->title), library_index_text(info->hook), info->year, library_index_text(info->genres),
        info->players_min, info->players_max, 0);
    game.cover = cover_pack_load(library_index_text(info->path));
    if (!game.cover && !info->is_disk) {
        game.boxart = ui_components_boxart_init(menu->storage_prefix, info->check_code, info->game_code, NULL, IMAGE_BOXART_FRONT);
    }
    game.may_ask = info;
}

/** While the box turns around, its back hides the change. */
static bool is_answered(void) {
    return game.asking >= game.answer_at + (ANSWER_SECONDS / 2);
}

static int get_weight(int i) {
    const library_game_t *info = library_index_get(i);
    return info->best == i && !library_check_is_missing(i) ? info->suggest : 0;
}

static bool pick_from_library(menu_t *menu) {
    int total = 0;
    for (int i = 0; i < library_index_count(); i++) {
        total += get_weight(i);
    }
    for (int attempt = 0; total > 0 && attempt < PICK_ATTEMPTS; attempt++) {
        int position = random_int(total);
        int i = -1;
        do {
            position -= get_weight(++i);
        } while (position >= 0);
        const library_game_t *info = library_index_get(i);
        if (!was_recent(library_index_text(info->path))) {
            load_library_game(menu, info);
            return true;
        }
    }
    return false;
}

/** Without the library file only the favorites and the games that were played are known. */
static bool pick_from_history(menu_t *menu) {
    int count = FAVORITES_COUNT + menu->playtime.count;
    int start = random_int(count);
    int reads = 0;
    for (int i = 0; i < count && reads < PICK_ATTEMPTS; i++) {
        int entry = (start + i) % count;
        const char *found = NULL;
        if (entry >= FAVORITES_COUNT) {
            found = menu->playtime.entries[entry - FAVORITES_COUNT].path;
        } else if (menu->bookkeeping.favorite_items[entry].bookkeeping_type == BOOKKEEPING_TYPE_ROM) {
            found = path_get(menu->bookkeeping.favorite_items[entry].primary_path);
        }
        if (!found || !found[0] || game_type_is_emulated(found) || was_recent(found)) {
            continue;
        }
        reads++;
        rom_info_t info;
        rom_load_options_t options = { .include_config = false, .include_long_description = false };
        path_t *path = path_create(found);
        if (rom_config_load_ex(path, &info, &options) != ROM_OK) {
            path_free(path);
            continue;
        }
        game.path = path;
        game.check_code = info.check_code;
        char genres[sizeof(info.metadata.genre) + 32];
        rom_metadata_format_list(genres, sizeof(genres), info.metadata.genre);
        make_text(info.metadata.name[0] ? info.metadata.name : info.title, info.metadata.short_desc, info.metadata.release_year,
            genres, info.metadata.players_min, info.metadata.players_max, 0);
        game.boxart = ui_components_boxart_init(menu->storage_prefix, info.check_code, info.game_code, info.title, IMAGE_BOXART_FRONT);
        return true;
    }
    return false;
}

static bool pick_game(menu_t *menu) {
    float side = game.side;
    free_game();
    bool found = library_index_count() > 0 ? pick_from_library(menu) : pick_from_history(menu);
    if (!found) {
        // All were shown, start over.
        memset(recent, 0, sizeof(recent));
        found = library_index_count() > 0 ? pick_from_library(menu) : pick_from_history(menu);
    }
    if (found) {
        recent[recent_next] = path_make_key(path_get(game.path));
        recent_next = (recent_next + 1) % RECENT_GAMES;
    }
    game.side = side > 0.0f ? -1.0f : 1.0f;
    game.color = UNKNOWN_COLOR;
    return found;
}

static const surface_t *get_cover(void) {
    return game.cover ? game.cover : game.boxart ? game.boxart->image : NULL;
}

/** The sides of the box have the average color of the edge of the cover. */
static color_t get_edge_color(const surface_t *cover) {
    int red = 0, green = 0, blue = 0, count = 0;
    for (int y = 0; y < cover->height; y++) {
        const uint16_t *row = (const uint16_t *)((const uint8_t *)cover->buffer + (y * cover->stride));
        for (int x = 0; x < cover->width; x += y < 4 || y >= cover->height - 4 ? 1 : cover->width - 1) {
            color_t pixel = color_from_packed16(row[x]);
            red += pixel.r;
            green += pixel.g;
            blue += pixel.b;
            count++;
        }
    }
    return RGBA32(red / count, green / count, blue / count, 0xFF);
}

/* Drawing */

static float smooth(float value) {
    value = fminf(1.0f, fmaxf(0.0f, value));
    return value * value * (3.0f - (2.0f * value));
}

static void draw_stars(float dt) {
    static const uint8_t brightness[] = { 0x38, 0x68, 0xA0, 0xE0 };
    rdpq_set_mode_fill(RGBA32(0, 0, 0, 0xFF));
    for (int level = 0; level < (int)(sizeof(brightness)); level++) {
        rdpq_set_fill_color(RGBA32(brightness[level], brightness[level], brightness[level], 0xFF));
        for (int i = level; i < STARS; i += sizeof(brightness)) {
            vec3_t *star = &stars[i];
            star->z -= dt * STAR_SPEED;
            float x = 320.0f + (star->x * 320.0f / star->z), y = HORIZON_Y + (star->y * 320.0f / star->z);
            if (star->z < 0.15f || x < 0.0f || x >= 637.0f || y < 0.0f || y >= 477.0f) {
                *star = (vec3_t){ random_float(-1.0f, 1.0f), random_float(-1.0f, 1.0f), 1.0f };
                continue;
            }
            int size = star->z < 0.4f ? 3 : 2;
            rdpq_fill_rectangle((int)x, (int)y, (int)x + size, (int)y + size);
        }
    }
}

/** Where the box is, seen from the camera. */
typedef struct {
    float cos, sin;         // Of the turn
    vec3_t position;
    bool mirrored;          // The reflection in the floor
    float floor;
} placement_t;

static vec3_t place_direction(const placement_t *at, vec3_t v) {
    return (vec3_t){ (v.x * at->cos) + (v.z * at->sin), at->mirrored ? -v.y : v.y, (v.z * at->cos) - (v.x * at->sin) };
}

static vec3_t place(const placement_t *at, vec3_t point) {
    vec3_t p = place_direction(at, point);
    p.x += at->position.x;
    p.y += at->mirrored ? (2.0f * at->floor) - at->position.y : at->position.y;
    p.z += at->position.z;
    return p;
}

static vertex_t make_vertex(const placement_t *at, vec3_t point, vec3_t normal, float s, float t) {
    vec3_t p = place(at, point);
    float light = 0.35f + (0.65f * fmaxf(0.0f, (normal.x * -0.3f) + (normal.y * -0.45f) + (normal.z * -0.84f)));
    float shine = 0.0f;
    if (at->mirrored) {
        light *= 0.4f * fmaxf(0.0f, 1.0f - ((p.y - at->floor) * 2.6f));
    } else {
        // The light is at the camera, a bit up and to the left. Flat faces shine where they mirror it.
        vec3_t half = { p.x + 0.9f, p.y + 0.9f, p.z };
        float facing = -((half.x * normal.x) + (half.y * normal.y) + (half.z * normal.z))
            / sqrtf((half.x * half.x) + (half.y * half.y) + (half.z * half.z));
        facing *= facing;
        facing *= facing;
        facing *= facing;
        facing *= facing;
        shine = 0.55f * fmaxf(0.0f, facing * facing);
    }
    float inv_w = 1.0f / p.z;
    return (vertex_t){
        .x = 320.0f + (p.x * inv_w * CAMERA_ZOOM), .y = HORIZON_Y + (p.y * inv_w * CAMERA_ZOOM),
        .r = light, .g = light, .b = light, .a = shine, .s = s, .t = t, .inv_w = inv_w,
    };
}

/** Draw a rectangle of the box. A picture that is too large for the texture memory takes several steps. */
static void draw_face(const placement_t *at, vec3_t corner, vec3_t right, vec3_t down, vec3_t normal, const surface_t *picture) {
    vec3_t middle = place(at, (vec3_t){
        corner.x + ((right.x + down.x) / 2), corner.y + ((right.y + down.y) / 2), corner.z + ((right.z + down.z) / 2),
    });
    normal = place_direction(at, normal);
    if ((normal.x * middle.x) + (normal.y * middle.y) + (normal.z * middle.z) >= 0.0f) {
        return;
    }

    int width = picture ? picture->width : CELL_WIDTH, height = picture ? picture->height : CELL_HEIGHT;
    int columns = MIN(CELLS_MAX, (width + CELL_WIDTH - 1) / CELL_WIDTH), rows = (height + CELL_HEIGHT - 1) / CELL_HEIGHT;
    vertex_t lines[2][CELLS_MAX + 1];
    for (int row = 0; row <= rows; row++) {
        vertex_t *above = lines[!(row & 1)], *line = lines[row & 1];
        int t = MIN(height, row * CELL_HEIGHT);
        float y = (float)t / height;
        for (int column = 0; column <= columns; column++) {
            int s = MIN(width, column * CELL_WIDTH);
            float x = (float)s / width;
            line[column] = make_vertex(at, (vec3_t){
                corner.x + (right.x * x) + (down.x * y), corner.y + (right.y * x) + (down.y * y), corner.z + (right.z * x) + (down.z * y),
            }, normal, s, t);
        }
        for (int column = 0; row > 0 && column < columns; column++) {
            if (picture) {
                rdpq_tex_upload_sub(TILE0, picture, NULL, above[column].s, above[column].t,
                    MIN(width, line[column + 1].s + 1), MIN(height, line[column].t + 1));
            }
            const rdpq_trifmt_t *format = picture ? &TRIFMT_SHADE_TEX : &TRIFMT_SHADE;
            rdpq_triangle(format, &above[column].x, &line[column].x, &above[column + 1].x);
            rdpq_triangle(format, &above[column + 1].x, &line[column].x, &line[column + 1].x);
        }
    }
}

static void set_mode(bool textured) {
    rdpq_set_mode_standard();
    if (textured) {
        rdpq_mode_combiner(RDPQ_COMBINER2((TEX0, 0, SHADE, 0), (0, 0, 0, 1), (ENV, COMBINED, SHADE_ALPHA, COMBINED), (0, 0, 0, 1)));
    } else {
        rdpq_mode_combiner(RDPQ_COMBINER2((PRIM, 0, SHADE, 0), (0, 0, 0, 1), (ENV, COMBINED, SHADE_ALPHA, COMBINED), (0, 0, 0, 1)));
    }
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_persp(textured);
    rdpq_set_env_color(RGBA32(0xFF, 0xFF, 0xFF, 0xFF));
}

/** One piece of the line of the question mark, from the last point to this one. */
static void draw_mark_piece(vertex_t *line, const placement_t *at, float x, float y, float across_x, float across_y) {
    vec3_t front = { 0, 0, -1 }, normal = place_direction(at, front);
    vertex_t last[2] = { line[0], line[1] };
    float z = BOX_DEPTH / -2;
    line[0] = make_vertex(at, (vec3_t){ x + (across_x * MARK_LINE), y + (across_y * MARK_LINE), z }, normal, 0, 0);
    line[1] = make_vertex(at, (vec3_t){ x - (across_x * MARK_LINE), y - (across_y * MARK_LINE), z }, normal, 0, 0);
    if (last[0].inv_w > 0.0f) {
        rdpq_triangle(&TRIFMT_SHADE, &last[0].x, &last[1].x, &line[0].x);
        rdpq_triangle(&TRIFMT_SHADE, &line[0].x, &last[1].x, &line[1].x);
    }
}

/** The front of a box that doesn't say which game it is. */
static void draw_unknown(const placement_t *at, float width, float height) {
    vec3_t front = { 0, 0, -1 }, normal = place_direction(at, front), middle = place(at, (vec3_t){ 0, 0, BOX_DEPTH / -2 });
    if ((normal.x * middle.x) + (normal.y * middle.y) + (normal.z * middle.z) >= 0.0f) {
        return;
    }
    float z = BOX_DEPTH / -2, x = 0.0f, y = MARK_Y;
    if (game.is_american) {
        float strip = 0.17f * width, left = (width / 2) - strip;
        rdpq_set_prim_color(RGBA32(0xC8, 0x18, 0x20, 0xFF));
        draw_face(at, (vec3_t){ left, height / -2, z }, (vec3_t){ strip, 0, 0 }, (vec3_t){ 0, height, 0 }, front, NULL);
        // Where the age rating is
        rdpq_set_prim_color(RGBA32(0xE8, 0xE8, 0xE8, 0xFF));
        draw_face(at, (vec3_t){ left + (0.25f * strip), 0.32f * height, z }, (vec3_t){ 0.5f * strip, 0, 0 }, (vec3_t){ 0, 0.12f * height, 0 }, front, NULL);
        x = strip / -2;
    }

    if (at->mirrored) {
        return;     // The clue is there.
    }

    rdpq_set_prim_color(fonts_get_color(STL_YELLOW));
    vertex_t line[2] = {0};
    const float step = (float)M_PI / 12;
    for (int i = 0; i <= 16; i++) {     // From the left over the top
        float angle = (float)M_PI + (step * i);
        float across_x = fm_cosf(angle), across_y = fm_sinf(angle);
        draw_mark_piece(line, at, x + (MARK_RADIUS * across_x), y + (MARK_RADIUS * across_y), across_x, across_y);
    }
    for (int i = 1; i <= 4; i++) {      // And back to the middle
        float angle = ((float)M_PI * 4 / 3) - (step * i);
        float across_x = -fm_cosf(angle), across_y = -fm_sinf(angle);
        draw_mark_piece(line, at, x + (MARK_RADIUS * (1.0f - across_x)), y + (MARK_RADIUS * (1.732f - across_y)), across_x, across_y);
    }
    draw_mark_piece(line, at, x, y + (2.0f * MARK_RADIUS), 1, 0);
    line[0].inv_w = 0.0f;
    draw_mark_piece(line, at, x, y + (2.45f * MARK_RADIUS), 1, 0);
    draw_mark_piece(line, at, x, y + (2.45f * MARK_RADIUS) + (2 * MARK_LINE), 1, 0);
}

static void draw_box(const placement_t *at, float width, float height, const surface_t *cover, color_t color) {
    float x = width / 2, y = height / 2, z = BOX_DEPTH / 2;
    vec3_t across = { width, 0, 0 }, back_across = { -width, 0, 0 }, down = { 0, height, 0 }, deep = { 0, 0, BOX_DEPTH };
    surface_t clip;
    uint16_t *palette;
    bool has_clip = clip_player_get_picture(&clip, &palette);

    set_mode(false);
    rdpq_set_prim_color(color);
    draw_face(at, (vec3_t){ -x, -y, -z }, deep, down, (vec3_t){ -1, 0, 0 }, NULL);
    draw_face(at, (vec3_t){ x, -y, -z }, deep, down, (vec3_t){ 1, 0, 0 }, NULL);
    draw_face(at, (vec3_t){ -x, -y, -z }, across, deep, (vec3_t){ 0, -1, 0 }, NULL);
    draw_face(at, (vec3_t){ -x, y, -z }, across, deep, (vec3_t){ 0, 1, 0 }, NULL);
    draw_face(at, (vec3_t){ x, -y, z }, back_across, down, (vec3_t){ 0, 0, 1 }, NULL);
    if (!cover) {
        draw_face(at, (vec3_t){ -x, -y, -z }, across, down, (vec3_t){ 0, 0, -1 }, NULL);
        if (game.question) {
            draw_unknown(at, width, height);
        }
    }

    set_mode(true);
    if (cover) {
        draw_face(at, (vec3_t){ -x, -y, -z }, across, down, (vec3_t){ 0, 0, -1 }, cover);
        if (!has_clip) {
            draw_face(at, (vec3_t){ x, -y, z }, back_across, down, (vec3_t){ 0, 0, 1 }, cover);
        }
    }
    if (has_clip) {
        float scale = 0.94f * fminf(width / clip.width, height / clip.height);
        float w = clip.width * scale, h = clip.height * scale;
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_tex_upload_tlut(palette, 0, 256);
        draw_face(at, (vec3_t){ w / 2, h / -2, z }, (vec3_t){ -w, 0, 0 }, (vec3_t){ 0, h, 0 }, (vec3_t){ 0, 0, 1 }, &clip);
    }
}

static void draw_game(void) {
    const surface_t *cover = get_cover();
    if (game.question && !is_answered()) {
        cover = NULL;
    } else if (cover && !game.color_known) {
        cover_pack_wait(cover);
        game.color = get_edge_color(cover);
        game.color_known = true;
    }
    color_t color = cover ? game.color : UNKNOWN_COLOR;     // The real one would be a hint
    float width = cover ? cover->width / PIXELS_PER_UNIT : UNKNOWN_WIDTH, height = cover ? cover->height / PIXELS_PER_UNIT : UNKNOWN_HEIGHT;
    float shrink = fminf(1.0f, fminf(1.38f / width, 1.06f / height));
    width *= shrink;
    height *= shrink;

    float in = 1.0f - fminf(1.0f, game.time / FLY_SECONDS);
    in = in * in * in;
    float out = fminf(1.0f, game.leaving / FLY_SECONDS);
    out = out * out * out;

    float turned, back = 0.0f;
    if (clip_player_is_open()) {
        back = smooth((game.time - BACK_START) / TURN_SECONDS) - smooth((game.time - BACK_END) / TURN_SECONDS);
        turned = smooth((game.time - BACK_START) / TURN_SECONDS) + smooth((game.time - BACK_END) / TURN_SECONDS);
    } else {
        turned = 2.0f * smooth((game.time - BACK_START) / (2.5f * TURN_SECONDS));
    }
    if (game.question) {
        turned += 2.0f * smooth((game.asking - game.answer_at) / ANSWER_SECONDS);
    }
    float yaw = ((float)M_PI * turned) + ((0.38f - (0.24f * back)) * fm_sinf(game.clock * 0.8f)) + (game.side * 3.5f * (out - in));
    placement_t at = {
        .cos = fm_cosf(yaw), .sin = fm_sinf(yaw), .floor = (height / 2) + FLOOR_GAP,
        .position = { game.side * 4.5f * (in - out), 0.02f * fm_sinf(game.clock * 1.7f), CAMERA_DISTANCE + (3.0f * (in + out)) },
    };
    at.mirrored = true;
    draw_box(&at, width, height, cover, color);
    at.mirrored = false;
    draw_box(&at, width, height, cover, color);
}

/** How much of the text can be seen, 0 to 1. */
static float get_text_shown(void) {
    // It closes and opens again when the box shows its cover.
    float change = game.question ? fabsf(game.asking - game.answer_at - (ANSWER_SECONDS / 2)) * 2.0f / ANSWER_SECONDS : 1.0f;
    return smooth((game.time - TEXT_START) / TEXT_SECONDS) * smooth(change) * (1.0f - smooth(game.leaving / TEXT_SECONDS));
}

static void draw_text(bool can_open) {
    float shown = get_text_shown();
    int half = (DISPLAY_WIDTH / 2) * shown;     // It opens from the middle.
    if (half <= 0) {
        return;
    }
    rdpq_set_scissor((DISPLAY_WIDTH / 2) - half, 0, (DISPLAY_WIDTH / 2) + half, DISPLAY_HEIGHT);
    rdpq_set_mode_standard();       // See render() in canvas.c
    rdpq_paragraph_render(game.question && !is_answered() ? game.question : game.text, (DISPLAY_WIDTH - TEXT_WIDTH) / 2, TEXT_Y);
    rdpq_set_scissor(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    if (can_open && button && shown == 1.0f) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
        rdpq_mode_alphacompare(1);
        bool asks = game.question && !is_answered();
        int x = VISIBLE_AREA_X1 - (asks ? 94 : 76);
        rdpq_sprite_blit(button, x, VISIBLE_AREA_Y0 + 4, NULL);
        rdpq_text_print(NULL, FNT_DEFAULT, x + 34, VISIBLE_AREA_Y0 + 23, asks ? "Answer" : "Open");
    }
}

bool screensaver_attract_start(menu_t *menu) {
    // Without the Expansion Pak there is no room for covers.
    if (!is_memory_expanded() || !menu_files_are_there()) {
        return false;
    }
    cover_pack_open(menu->storage_prefix);
    if (!pick_game(menu)) {
        return false;
    }
    button = sprite_load("rom:/attract_a_button.sprite");
    for (int i = 0; i < STARS; i++) {
        stars[i] = (vec3_t){ random_float(-1.0f, 1.0f), random_float(-1.0f, 1.0f), random_float(0.2f, 1.0f) };
    }
    return true;
}

void screensaver_attract_stop(void) {
    free_game();
    if (button) {
        rspq_wait();
        sprite_free(button);
        button = NULL;
    }
}

void screensaver_attract_next(void) {
    game.wants_next = true;
}

bool screensaver_attract_open(menu_t *menu) {
    if (game.question && !is_answered()) {
        game.answer_at = fminf(game.answer_at, game.asking);
        return false;
    }
    // The text tells which game it is.
    if (!game.path || get_text_shown() <= 0.0f || file_is_missing(path_get(game.path))) {
        return true;
    }
    if (game.is_disk) {
        path_free(menu->load.disk_path);
        menu->load.disk_path = path_clone(game.path);
        menu->next_mode = MENU_MODE_LOAD_DISK;
    } else {
        path_free(menu->load.rom_path);
        menu->load.rom_path = path_clone(game.path);
        menu->next_mode = MENU_MODE_LOAD_ROM;
    }
    menu->load.load_history_id = -1;
    menu->load.load_favorite_id = -1;
    menu->load.back_mode = menu->mode;
    sound_play_effect(SFX_ENTER);
    return true;
}

void screensaver_attract_draw(menu_t *menu, surface_t *display, float dt, bool can_open) {
    if (game.may_ask && game.time > 0.0f) {
        ask(menu, game.may_ask);
        game.may_ask = NULL;
    }
    game.clock += dt;
    if (game.question && game.time >= ARRIVED && game.asking < game.answer_at + ANSWER_SECONDS) {
        game.asking += dt;
    } else {
        game.time += dt;
    }
    if (game.wants_next || game.time >= GAME_SECONDS - FLY_SECONDS) {
        game.leaving += dt;
    }
    if (game.path ? game.leaving >= FLY_SECONDS : game.time >= RETRY_SECONDS) {
        pick_game(menu);
    }
    if (game.path && !game.clip_opened && game.leaving == 0.0f && game.time >= CLIP_OPEN) {
        game.clip_opened = true;
        clip_player_open(menu->storage_prefix, game.check_code);
    }

    rdpq_attach_clear(display, NULL);
    draw_stars(dt);
    if (game.path) {
        draw_game();
        draw_text(can_open);
    }
    rdpq_detach_show();
    clip_player_poll();
}
