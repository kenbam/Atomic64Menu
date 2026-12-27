/**
 * @file poster_type.c
 * @brief Type of any size for Poster, from one picture of the letters
 * @ingroup menu
 */

#include <math.h>
#include <string.h>

#include "../canvas.h"
#include "look_draw.h"
#include "poster_type.h"
#include "utils/utils.h"

#define LETTER_WIDTH    (48)        // In the picture
#define LETTER_HEIGHT   (64)
#define LETTER_STRIDE   (LETTER_WIDTH / 2)
#define LETTER_BYTES    (LETTER_HEIGHT * LETTER_STRIDE)
#define CAPITAL         (56.0f)
#define LETTER_GAP      (3)
#define SPACE           (13)
#define LINE_GAP        (5)
#define TWO_LINES       (40)        // Two lines in less than this are too small to read
#define WORDS_MAX       (12)
#define KEPT            (24)        // Discover without covers has 13 names

// Order and widths are from assets/look/letters.sh
static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789&'!.,:-?()/+";
static const uint8_t widths[] = {
    30, 27, 28, 28, 23, 22, 28, 28, 11, 27, 29, 23, 44, 27, 28, 27, 29, 27, 28, 25, 27, 29, 45, 30, 28, 25,
    30, 19, 30, 29, 31, 30, 30, 28, 29, 30, 32, 11, 11, 11, 12, 11, 16, 30, 16, 16, 25, 21,
};

typedef struct {
    surface_t image;
    char text[POSTER_CHARS];
    float x, y, size, angle;        // The upper left corner of the first letter
    color_t color;
    bool is_rough;
} line_t;

void poster_turn (float corners[8], float x, float y, float w, float h, float angle) {
    const float c = cosf(angle), s = sinf(angle);
    for (int i = 0; i < 4; i++) {
        float dx = i == 1 || i == 2 ? w / 2 : -w / 2, dy = i >= 2 ? h / 2 : -h / 2;
        corners[i * 2] = x + (dx * c) + (dy * s);
        corners[(i * 2) + 1] = y + (dy * c) - (dx * s);
    }
}

area_t poster_bounds (const float c[8]) {
    return (area_t) {
        floorf(fminf(fminf(c[0], c[2]), fminf(c[4], c[6]))), floorf(fminf(fminf(c[1], c[3]), fminf(c[5], c[7]))),
        ceilf(fmaxf(fmaxf(c[0], c[2]), fmaxf(c[4], c[6]))), ceilf(fmaxf(fmaxf(c[1], c[3]), fmaxf(c[5], c[7]))),
    };
}

float poster_width (const char *text) {
    int width = -LETTER_GAP;
    for (; *text; text++) {
        const char *at = strchr(letters, *text);
        width += *text == ' ' ? SPACE : at ? widths[at - letters] + LETTER_GAP : 0;
    }
    return width / CAPITAL;
}

static void draw_line (const void *data, const area_t *clip) {
    const line_t *it = data;
    const float scale = it->size / CAPITAL, c = cosf(it->angle), s = sinf(it->angle);
    rdpq_set_mode_standard();
    // (alpha - 0.25) * 1.7, so that the edges are still sharp when the letters are large. More would leave the range of the RDP.
    // It is written so that one cycle is enough, because the letters cover half the screen.
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, ENV, PRIM, TEX0)));
    if (it->is_rough) {
        rdpq_mode_alphacompare(128);    // Without smooth edges the RDP doesn't have to read what is below.
    } else {
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    }
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_set_prim_color(RGBA32(it->color.r, it->color.g, it->color.b, 180));
    rdpq_set_env_color(RGBA32(0, 0, 0, 155));
    // All letters have the same size, so only the picture changes. It is loaded as if it had 16 bits, like rdpq_tex_upload does.
    rdpq_set_tile(TILE1, FMT_RGBA16, 0, 0, NULL);
    rdpq_set_tile(TILE0, FMT_I4, 0, LETTER_STRIDE, NULL);
    rdpq_set_tile_size(TILE0, 0, 0, LETTER_WIDTH, LETTER_HEIGHT);
    float pen = 0.0f;
    for (const char *text = it->text; *text; text++) {
        const char *at = strchr(letters, *text);
        if (*text == ' ' || !at) {
            pen += *text == ' ' ? SPACE : 0;
            continue;
        }
        int letter = at - letters;
        // There is 1 pixel of room at the left and above.
        float v[4][5], w = widths[letter] + 2;
        for (int i = 0; i < 4; i++) {
            float u = i == 1 || i == 2 ? w : 0, t = i >= 2 ? LETTER_HEIGHT : 0;
            float dx = (pen + u - 1) * scale, dy = (t - 1) * scale;
            v[i][0] = it->x + (dx * c) + (dy * s);
            v[i][1] = it->y + (dy * c) - (dx * s);
            v[i][2] = u;
            v[i][3] = t;
            v[i][4] = 1.0f;
        }
        pen += widths[letter] + LETTER_GAP;
        // While a page opens, a line is drawn once for each part of the screen that changes.
        area_t area = poster_bounds((float[8]) { v[0][0], v[0][1], v[1][0], v[1][1], v[2][0], v[2][1], v[3][0], v[3][1] });
        if (!area_intersect(&area, clip)) {
            continue;
        }
        rdpq_set_texture_image_raw(0, PhysicalAddr(it->image.buffer) + (letter * LETTER_BYTES), FMT_RGBA16, LETTER_STRIDE / 2, LETTER_HEIGHT);
        rdpq_load_block(TILE1, 0, 0, LETTER_BYTES / 2, LETTER_STRIDE);
        if (it->is_rough && it->angle == 0.0f) {
            // Much faster than triangles, but only exact to a quarter of a pixel.
            rdpq_texture_rectangle_scaled(TILE0, v[0][0], v[0][1], v[2][0], v[2][1], v[0][2], v[0][3], v[2][2], v[2][3]);
            continue;
        }
        rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[2]);
        rdpq_triangle(&TRIFMT_TEX, v[0], v[2], v[3]);
    }
}

static void add_line (const char *text, float x, float y, float around_x, float around_y, float size, float angle, color_t color, bool is_rough) {
    const surface_t *image = look_image_get(0);
    if (!image) {
        return;
    }
    const float c = cosf(angle), s = sinf(angle), dx = x - around_x, dy = y - around_y;
    line_t it;
    memset(&it, 0, sizeof(it));
    it.image = *image;
    strlcpy(it.text, text, sizeof(it.text));
    it.x = around_x + (dx * c) + (dy * s);
    it.y = around_y + (dy * c) - (dx * s);
    it.size = size;
    it.angle = angle;
    it.color = color;
    it.is_rough = is_rough;
    // From the upper left corner to below the comma
    float corners[8], w = (poster_width(it.text) * size) + 8, h = (size * LETTER_HEIGHT / CAPITAL) + 8, mx = (w / 2) - 4, my = (h / 2) - 4;
    poster_turn(corners, it.x + (mx * c) + (my * s), it.y + (my * c) - (mx * s), w, h, angle);
    canvas_custom(poster_bounds(corners), draw_line, &it, sizeof(it));
}

void poster_line (const char *text, float x, float y, float around_x, float around_y, float size, float angle, color_t color) {
    add_line(text, x, y, around_x, around_y, size, angle, color, false);
}

void poster_block (const poster_block_t *block, float x, float y, float around_x, float around_y, float scale, float angle, color_t color, int rough_from) {
    for (int i = 0; i < block->count; i++) {
        add_line(block->lines[i].text, x, y + (block->lines[i].y * scale), around_x, around_y, block->lines[i].size * scale, angle, color, i >= rough_from);
    }
}

/** In the letters that there are. False if one is missing. */
static bool make_plain (char *out, size_t size, const char *text) {
    // U+00C0 to U+00FF without their accents
    static const char base[] = "AAAAAAACEEEEIIIIDNOOOOO*OUUUUY*SAAAAAAACEEEEIIIIDNOOOOO*OUUUUY*Y";
    size_t used = 0;
    for (; *text && used < size - 1; text++) {
        uint8_t c = *text, more = text[1];
        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        } else if (c == '_') {
            c = ' ';
        } else if (c == '[' || c == ']') {
            c = c == '[' ? '(' : ')';
        } else if (c == 0xC3 && more >= 0x80 && more < 0xC0) {
            c = base[more - 0x80];
            text++;
        } else if (c == 0xE2 && more == 0x80 && text[2]) {
            // Dashes, quotes and three dots
            text += 2;
            c = (uint8_t)*text < 0x98 ? '-' : (uint8_t)*text < 0xA0 ? '\'' : '.';
            if ((uint8_t)*text == 0xA6 && used < size - 3) {
                out[used++] = c;
                out[used++] = c;
            }
        }
        if (c != ' ' && !strchr(letters, c)) {
            return false;
        }
        out[used++] = c;
    }
    out[used] = '\0';
    return *text == '\0';
}

typedef struct {
    int count;
    char *text[WORDS_MAX];
    float width[WORDS_MAX];
    int length[WORDS_MAX];
} words_t;

/** Fill the lines with words. A set bit is a new line after that word. False if a line is too long. */
static bool get_widths (float *widths, const words_t *words, int breaks) {
    int line = 0, length = 0;
    widths[0] = 0.0f;
    for (int i = 0; i < words->count; i++) {
        widths[line] += (length ? (SPACE + LETTER_GAP) / CAPITAL : 0.0f) + words->width[i];
        length += words->length[i] + 1;
        if (length > POSTER_CHARS) {
            return false;
        }
        if ((breaks >> i) & 1) {
            widths[++line] = 0.0f;
            length = 0;
        }
    }
    return true;
}

/** Of all lines, if they are as wide as the block. */
static float get_height (const float *widths, int lines, float width, float size_max) {
    float height = -LINE_GAP;
    for (int i = 0; i < lines; i++) {
        height += fminf(size_max, width / widths[i]) + LINE_GAP;
    }
    return height;
}

static void set_lines (poster_block_t *block, const words_t *words, int breaks, float size_max) {
    float y = 0.0f;
    int line = 0;
    for (int i = 0; i < words->count; i++) {
        char *text = block->lines[line].text;
        size_t used = strlen(text);
        snprintf(text + used, POSTER_CHARS - used, "%s%s", used ? " " : "", words->text[i]);
        if ((breaks >> i) & 1 || i + 1 == words->count) {
            block->lines[line].size = fminf(size_max, block->width / poster_width(text));
            block->lines[line].y = y;
            y += block->lines[line++].size + LINE_GAP;
        }
    }
    block->count = line;
    block->height = y - LINE_GAP;
}

/** Of all ways to break the name, take the one whose smallest line is the largest. */
static bool find_best (poster_block_t *best, const char *name, float width, float height, float size_max) {
    char text[96], *rest;
    words_t words = { 0 };
    if (!make_plain(text, sizeof(text), name)) {
        return false;
    }
    for (char *word = strtok_r(text, " ", &rest); word; word = strtok_r(NULL, " ", &rest)) {
        if (words.count == WORDS_MAX) {
            return false;
        }
        words.text[words.count] = word;
        words.width[words.count] = poster_width(word);
        words.length[words.count++] = strlen(word);
    }
    float best_score = 0.0f;
    int best_breaks = 0;
    memset(best, 0, sizeof(*best));
    for (int breaks = 0; words.count > 0 && breaks < 1 << (words.count - 1); breaks++) {
        float widths[POSTER_LINES], used = width;
        const int lines = __builtin_popcount(breaks) + 1;
        if (lines > POSTER_LINES || (lines > 1 && height < TWO_LINES) || !get_widths(widths, &words, breaks)) {
            continue;
        }
        float high = get_height(widths, lines, used, size_max);
        for (int i = 0; i < 4 && high > height; i++) {
            used *= height / high;
            high = get_height(widths, lines, used, size_max);
        }
        if (high > height + 1) {
            continue;
        }
        float score = size_max;
        for (int i = 0; i < lines; i++) {
            score = fminf(score, used / widths[i]);
        }
        for (int i = 0; i + 1 < words.count; i++) {
            // A good place for a break
            score *= (breaks >> i) & 1 && words.text[i][words.length[i] - 1] == ':' ? 1.15f : 1.0f;
        }
        if (score > best_score) {
            best_score = score;
            best_breaks = breaks;
            best->width = used;
        }
    }
    if (best_score <= 0.0f) {
        return false;
    }
    set_lines(best, &words, best_breaks, size_max);
    return true;
}

const poster_block_t *poster_lay_out (const char *name, float width, float height, float size_max) {
    // Finding the best way can take a few milliseconds, so the last ones are kept.
    static struct {
        uint32_t key;
        bool works;
        poster_block_t block;
    } kept[KEPT];
    static int oldest = 0;
    if (!look_image_get(0) || !name[0]) {
        return NULL;
    }
    uint32_t key = look_hash(name) ^ ((uint32_t)((width * 1031) + (height * 7)) * 0x9E3779B1) ^ 1;
    for (int i = 0; i < KEPT; i++) {
        if (kept[i].key == key) {
            return kept[i].works ? &kept[i].block : NULL;
        }
    }
    int i = oldest;
    oldest = (oldest + 1) % KEPT;
    kept[i].key = key;
    kept[i].works = find_best(&kept[i].block, name, width, height, size_max);
    return kept[i].works ? &kept[i].block : NULL;
}
