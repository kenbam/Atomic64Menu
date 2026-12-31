/**
 * @file look_screens.c
 * @brief Lists of games, Discover and the page of a game, for all looks
 * @ingroup menu
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../canvas.h"
#include "../library_index.h"
#include "../players.h"
#include "list_window.h"
#include "../ui_components/constants.h"
#include "look_draw.h"
#include "utils/utils.h"

#define HOOK_MAX        (90)        // Letters
#define ROW_PICTURES    (20)
#define ROW_KEEP_FRAMES (60)        // Long after the last frame that shows them
#define RUSH_FRAMES     (6)
#define ROW_TEXT_FRAMES (4)         // While the list moves, the texts of a row are asked for this seldom
#define ROWS_NEW        (2)         // In a frame after a jump
#define PAGE_KEEP_FRAMES (3)        // The same on a page, which needs the memory
#define ROW_GAP_MARGIN  (4)
#define ROW_MEMORY_SHARED (256 * 1024)  // Covers may count this part of the pictures as free
#define TILES           (4)         // In a shelf
#define CALM_SECONDS    (0.25f)     // Faster steps than this don't turn the art
#define SLIDE_WAIT      (1.5f)
#define SLIDE_SPEED     (40.0f)
#define SLIDE_END       (1.5f)
#define BUTTONS_MAX     (5)
#define BUTTONS_HEIGHT  (130)

static spring_t scroll, bar, turn, lift, kick;
static float still_for;             // Seconds since the selection changed
static int still_frames;
static bool is_rushing;             // The button is held
static int last_selected = -1, last_key = -2;
static int top;
static area_t rows_clip;

/** The large style if every word fits in it, else a smaller one. */
static const type_t *fitting (const type_t *large, int width, const char *text) {
    const type_t *smaller = large == &look_active->big_title ? &look_active->title : large == &look_active->title ? &look_active->row_text : NULL;
    char word[64];
    for (const char *at = text; *at;) {
        size_t length = strcspn(at, " ");
        snprintf(word, sizeof(word), "%.*s", (int)length, at);
        if (look_text_width(large, word) > width - 8) {
            return smaller ? fitting(smaller, width, text) : large;
        }
        at += length + strspn(at + length, " ");
    }
    return large;
}

/** `key` is different for each thing that can be selected. */
static void step_motion (int key, int step) {
    still_for += look_dt;
    still_frames++;
    if (key != last_key) {
        bool calm = still_for > CALM_SECONDS;
        turn = (spring_t) { .value = calm ? 1.0f : 0.0f, .started = true };
        lift = (spring_t) { .value = 0.0f, .started = true };
        kick.speed += calm ? step * 5.0f : 0.0f;
        last_key = key;
        is_rushing = still_frames < RUSH_FRAMES;
        still_for = 0.0f;
        still_frames = 0;
    }
    is_rushing = is_rushing && still_frames < RUSH_FRAMES;
    look_step(&turn, 0.0f, 180, 18);
    look_step(&lift, 1.0f, 420, 26);
    look_step(&kick, 0.0f, 180, 18);
}

/** As wide as the place, but not higher than it. */
static float art_width (const box_t *place, const surface_t *cover) {
    return cover && place->h ? fminf(place->w, (float)place->h * cover->width / cover->height) : place->w;
}

/** What is in the selected folder. */
static struct {
    char path[256];
    bool is_wanted, is_known;
    int count, best[LOOK_PILE];
    int items;              // Files and folders, -1 if not known
    int library;            // The number of games in the library when it was counted
} folder;

void look_set_folder (const char *directory, const char *name, int count) {
    const char *start = strchr(directory, ':');
    start = start ? start + 1 : directory;
    start += *start == '/';
    char path[sizeof(folder.path)];
    size_t length = strlen(start);
    int needed = snprintf(path, sizeof(path), "%s%s%s/", start, length && start[length - 1] != '/' ? "/" : "", name);
    if (needed >= (int)sizeof(path)) {
        return;
    }
    if (strcmp(path, folder.path) != 0) {
        strcpy(folder.path, path);
        folder.is_known = false;
    }
    folder.items = count;
    folder.is_wanted = true;
}

static void look_into_folder (void) {
    folder.count = 0;
    size_t length = strlen(folder.path);
    int points[LOOK_PILE] = { -1, -1, -1 };
    for (int i = 0; i < library_index_count(); i++) {
        const library_game_t *game = library_index_get(i);
        if (strncasecmp(library_index_text(game->path), folder.path, length) != 0) {
            continue;
        }
        folder.count++;
        for (int j = 0; j < LOOK_PILE; j++) {
            if (game->suggest > points[j]) {
                for (int k = LOOK_PILE - 1; k > j; k--) {
                    points[k] = points[k - 1];
                    folder.best[k] = folder.best[k - 1];
                }
                points[j] = game->suggest;
                folder.best[j] = i;
                break;
            }
        }
    }
    folder.is_known = true;
    folder.library = library_index_count();
}

/** What is in the folder: "12 games", or empty while it isn't known */
static const char *describe_folder (void) {
    static char text[24];
    int count = folder.is_known && folder.count > 0 ? folder.count : folder.items;
    if (!folder.is_known || count < 0) {
        return "";
    }
    snprintf(text, sizeof(text), count == 0 ? "Empty" : "%d %s%s", count, folder.count > 0 ? "game" : "item", count == 1 ? "" : "s");
    return text;
}

static cartridge_t cartridge;          // Of the game that is drawn

static void draw_art (const box_t *place, int game, const char *name, bool is_folder, const surface_t *cover, look_screen_t screen) {
    if (!look_active->art) {
        return;
    }
    // The color of the game comes from its cover, even if there is other art.
    const surface_t *own = !cover || !look_has_cover_color(game) ? look_cover(game) : NULL;
    cover = cover ? cover : own;
    float width = art_width(place, cover);
    look_art_t it = {
        .game = game, .name = name, .cover = cover, .color = look_color(game, name), .cartridge = cartridge, .is_folder = is_folder, .inside = is_folder ? describe_folder() : "",
        .x = place->x, .y = place->y, .w = width, .turn = turn.value, .kick = kick.value,
    };
    int pile = 0;
    for (int i = 0; is_folder && folder.is_known && i < MIN(folder.count, LOOK_PILE); i++) {
        it.pile[pile] = look_cover(folder.best[i]);
        pile += it.pile[pile] != NULL;
    }
    look_active->art(&it, screen);
}

static void draw_list_art (const list_row_t *row) {
    cartridge = row->system ? row->system->cartridge : CARTRIDGE_OWN;
    draw_art(&look_active->list_art, row->game, row->text, row->is_folder, NULL, LOOK_LIST);
    cartridge = CARTRIDGE_OWN;
}

/** Without the black bars that some of them have. */
static surface_t crop_photo (const surface_t *image) {
    static struct { void *buffer; int width, height; uint32_t pixels; area_t area; } last;
    // The next picture is often at the same address.
    uint32_t pixels = 0;
    for (int i = 0; i < 64; i++) {
        const uint16_t *line = UncachedAddr((uint8_t *)image->buffer + ((((i * 29) % 64) * image->height / 64) * image->stride));
        pixels = (pixels * 31) + line[i * image->width / 64];
    }
    area_t area = last.area;
    if (last.buffer != image->buffer || last.width != image->width || last.height != image->height || last.pixels != pixels) {
        area = (area_t) { image->width, image->height, 0, 0 };
        for (int y = 0; y < image->height; y++) {
            const uint16_t *line = UncachedAddr((uint8_t *)image->buffer + (y * image->stride));
            for (int x = 0; x < image->width; x += 4) {
                if (line[x] & 0xE738) {     // Any color from 1/8 up
                    area = (area_t) { MIN(area.x0, x), MIN(area.y0, y), MAX(area.x1, x + 4), MAX(area.y1, y + 1) };
                }
            }
        }
        area.x1 = MIN(area.x1, image->width);
        if (area.x1 - area.x0 < 8 || area.y1 - area.y0 < 8) {
            area = (area_t) { 0, 0, image->width, image->height };
        }
        area.y0 = ALIGN(area.y0, 4);     // The RDP needs an address that is a multiple of 8, whatever the width
        last.buffer = image->buffer;
        last.width = image->width;
        last.height = image->height;
        last.pixels = pixels;
        last.area = area;
    }
    return surface_make_sub((surface_t *)image, area.x0, area.y0, area.x1 - area.x0, area.y1 - area.y0);
}

/** A print of a picture that isn't the front of the box. Returns its area. */
static component_rect_t draw_photo (const box_t *place, const surface_t *image) {
    const int border = 6;
    surface_t photo = crop_photo(image);
    float width = fminf(place->w, 200.0f * photo.width / photo.height);
    float height = width * photo.height / photo.width, x = place->x - (width / 2), y = place->y - height - border;
    const area_t paper = look_area(x - border, y - border, width + (2 * border), height + (2 * border));
    look_shadow((area_t) { paper.x0 + 4, paper.y0 + 4, paper.x1 + 4, paper.y1 + 4 }, paper, 110);
    look_rect(paper, RGBA32(236, 234, 228, 255));
    look_box(&photo, RGBA32(236, 234, 228, 255), place->x, y + (height / 2), width, 0.0f, 0.0f, 0.0f);
    return (component_rect_t) { x, y, width, height };
}

static void draw_about_panel (const box_t *box) {
    if (look_active->panel) {
        look_active->panel(look_area(box->x, box->y, box->w, box->h), PANEL_ABOUT);
    }
}

void look_format_facts (char *out, size_t size, int game) {
    const library_game_t *info = library_index_get(game);
    int length = info->year ? snprintf(out, size, "%d", info->year) : 0;
    out[length] = '\0';
    if (info->players_max > 1) {
        snprintf(out + length, size - length, "%s%d-%d players", length ? ", " : "", info->players_min, info->players_max);
    } else if (info->players_max == 1) {
        snprintf(out + length, size - length, "%s1 player", length ? ", " : "");
    }
}

/** Title, facts and what the game is about, from the top of the box down. */
static void draw_about (const box_t *box, const type_t *title, const char *name, const char *facts, const char *kind, const char *played, const char *chosen, const char *hook) {
    const look_t *look = look_active;
    int y = box->y, bottom = box->y + box->h;
    if (title && name[0]) {
        const type_t *fits = fitting(title, box->w, name);
        y += look_text_block(fits, title->color, box->x, y, box->w, box->h * 2 / 3, name) + look->fact_gap;
    }
    const char *lines[] = { facts, kind, chosen, played };
    for (int i = 0; i < 4; i++) {
        if (lines[i] == kind && hook[0]) {
            // The hook is more fun than who made it, if there isn't room for both.
            int rows = 1 + (look_text_width(&look->body, hook) / (box->w * 0.88f)), kind_rows = 1 + (look_text_width(&look->fact, kind) / box->w);
            int end = y + look->body_gap + (rows * 25);
            if (end <= bottom && end + (kind_rows * 24) > bottom) {
                continue;
            }
        }
        if (lines[i][0] && bottom - y > 20) {
            y += (lines[i] == kind ? look_text_whole : look_text_block)(&look->fact, look->fact.color, box->x, y, box->w, MIN(bottom - y, 48), lines[i]);
        }
    }
    y += look->body_gap;
    if (bottom - y > 20) {
        bool is_long = strlen(hook) > HOOK_MAX;     // Of a homebrew, where the beginning is better than nothing
        (is_long ? look_text_block : look_text_whole)(&look->body, look->body.color, box->x, y, box->w, bottom - y, hook);
    }
}

/** `room` is what the selected row needs below it. */
static float scroll_to (int count, int selected, float row, float height, float room) {
    int visible = height / row;
    top = list_window_top(top, count, selected, visible);
    if (fabsf(scroll.value - (top * row)) > list_window_lag(visible) * row) {
        scroll.started = false;
        bar.started = false;
    }
    const look_t *look = look_active;
    // While scrolling fast and at the end, the selected one has to stay visible.
    float low = ((selected + 1) * row) + room - height, high = selected * row;
    look_step(&scroll, fmaxf(low, fminf(high, top * row)), look->scroll_stiffness ? look->scroll_stiffness : 1200.0f, look->scroll_stiffness ? look->scroll_damping : 70.0f);
    scroll.value = fmaxf(low, fminf(high, scroll.value));
    return scroll.value;
}

/** How far a long name has moved to the left, so that one can read its end. */
static float get_slide (int hidden) {
    if (hidden <= 0) {
        return 0.0f;
    }
    // It rests at both ends, every time.
    float at = fmodf(still_for, SLIDE_WAIT + (hidden / SLIDE_SPEED) + SLIDE_END) - SLIDE_WAIT;
    return fmaxf(0.0f, fminf(hidden, at * SLIDE_SPEED));
}

static void clip_rows (void) {
    canvas_set_clip(rows_clip.x0, rows_clip.y0, rows_clip.x1, rows_clip.y1);
}

static void draw_nothing (const void *data, const area_t *part) {
}

/** While the list scrolls all of it changes. One large area is drawn faster than many small ones that overlap. */
static void redraw_list_at_once (void) {
    static uint32_t frame = 0;
    if (look_active->bar_over_text && fabsf(scroll.speed) > 20.0f) {
        frame++;
        area_t area = rows_clip;
        area.x0 = look_active->is_ground_seen ? look_active->list.x : area.x0;      // The ground is drawn too
        canvas_custom(area, draw_nothing, &frame, sizeof(frame));
    }
}

static void clip_to_list (void) {
    const box_t *list = &look_active->list;
    // The selected row can be larger than its place.
    int more = look_active->selected_height ? (look_active->selected_height - look_active->row_height) / 2 : 0;
    rows_clip = (area_t) { MAX(0, list->x - 40), list->y - more, list->x + list->w + look_active->row_overhang, list->y + list->h };
    clip_rows();
}

static void fade_edge (int x, int step, const look_row_t *row) {
    color_t color = row->ground;
    int bottom = MIN(look_active->list.y + look_active->list.h, (int)(row->y + row->h));
    for (int i = 0; i < 4; i++, x += step) {
        color.a = 224 - (i * 56);
        look_glass((area_t) { x, row->y, x + 4, bottom }, color);
    }
}

static void draw_row_text (const look_row_t *row, const list_row_t *text) {
    const look_t *look = look_active;
    const type_t *type = row->selected ? &look->row_selected_text : &look->row_text;
    float base = row->y + (row->h / 2) + (row->selected && look->row_selected_base ? look->row_selected_base : look->row_base);
    int right = row->text_right;
    if (text->detail[0] && !row->hide_detail) {
        int width = look_text_width(&look->detail, text->detail) + 1;
        look_text(&look->detail, row->detail_color, (row->detail_right ? row->detail_right : right) - width, row->y + (row->h / 2) + look->row_base, width, text->detail);
        right -= row->detail_right ? 0 : width + 12;
    }
    int width = right - row->text_x;
    float slide = 0.0f;
    if (row->selected) {
        int note = text->note[0] ? look_text_width(&look->detail, text->note) + 8 : 0;
        int full = look_text_width(type, text->text) + note;
        if (full > width && look->has_smaller_row) {
            type = &look->row_selected_smaller;
            full = look_text_width(type, text->text) + note;
            base -= 1;
        }
        slide = get_slide(full - width);
        if (slide > 0.0f) {
            area_t name = look_area(row->text_x, row->y, right - row->text_x, row->h);
            if (area_intersect(&name, &rows_clip)) {
                canvas_set_clip(name.x0, name.y0, name.x1, name.y1);
                look_text_note(type, row->color, row->text_x - slide, base, full + 4, text->text, text->note);
                if (row->ground.a) {
                    fade_edge(row->text_x, 4, row);
                    if (slide < full - width) {
                        fade_edge(right - 4, -4, row);
                    }
                }
                clip_rows();
            }
            return;
        }
    }
    look_text_note(type, row->color, row->text_x, base, width, text->text, row->hide_note ? "" : text->note);
}

/** Rows that aren't selected, as pictures. */
typedef struct {
    surface_t picture;
    uint32_t key, used;
    uint16_t color;
    bool has_cover;
    int16_t gap_x0, gap_x1;     // The empty part between the name and the detail
} row_picture_t;

static row_picture_t row_pictures[ROW_PICTURES];
static uint32_t row_frame = 0;
static int new_rows = 0;                // Pictures made for them in this frame
static int frames_without_list = 0;
static int details = 0;                 // Rows up to this far from the selected one have more than a name

int look_rows_memory (void) {
    int bytes = 0;
    for (int i = 0; i < ROW_PICTURES; i++) {
        bytes += row_pictures[i].picture.stride * row_pictures[i].picture.height;
    }
    return MIN(bytes, ROW_MEMORY_SHARED);
}

void look_rows_poll (bool is_page) {
    frames_without_list++;
    if (row_pictures[0].picture.buffer && frames_without_list >= (is_page ? PAGE_KEEP_FRAMES : ROW_KEEP_FRAMES)) {
        // Waiting for the RDP would take the time of a whole frame.
        for (int i = 0; i < ROW_PICTURES; i++) {
            if (row_pictures[i].picture.buffer) {
                canvas_call_deferred(free_uncached, row_pictures[i].picture.buffer);
            }
            row_pictures[i] = (row_picture_t) { 0 };
        }
    }
}

void look_rows_free (void) {
    for (int i = 0; i < ROW_PICTURES; i++) {
        surface_free(&row_pictures[i].picture);
        row_pictures[i] = (row_picture_t) { 0 };
    }
}

static uint32_t get_row_key (const list_row_t *text, bool is_favorite, color_t ground) {
    uint32_t key = look_hash(text->text) ^ (color_to_packed32(ground) * 0x9E3779B1);
    key = (key * 31) + look_hash(text->note);
    key = (key * 31) + look_hash(text->detail);
    key = (key * 31) + (uint32_t)(text->bar * 1000) + 1;
    key = (key * 31) + text->game;
    return (key * 31) + (text->is_folder ? 1 : 0) + (is_favorite ? 2 : 0) + (text->bar > 0 ? 4 : 0);
}

/** All at once, before the covers take the memory. */
static void make_row_pictures (int width, int height) {
    if (row_pictures[0].picture.buffer) {
        return;
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);      // Slow: it looks at every free piece.
    int count = MIN(ROW_PICTURES, (look_active->list.h / height) + 3);
    int size = count * width * height * 2;
    if (heap.total - heap.used < size + COVERS_KEEP_FREE - MIN(size, ROW_MEMORY_SHARED)) {
        // Next to rows of text there is only the cover of the selected game.
        if (look_active->has_text_rows || frames_without_list > 1) {
            look_covers_trim();     // Those of the last screen. The memory is free in the next frame.
        }
        return;
    }
    for (int i = 0; i < count; i++) {
        row_pictures[i].picture = surface_alloc(FMT_RGBA16, width, height);
    }
}

/** Where nothing was drawn, if what is behind it stays. The RDP takes as long for an empty pixel as for any other. */
static void find_gap (row_picture_t *it, const look_row_t *row, const list_row_t *text) {
    const look_t *look = look_active;
    int width = text->detail[0] && !row->hide_detail ? look_text_width(&look->detail, text->detail) + 1 : 0;
    float end = row->text_x + look_text_width(&look->row_text, text->text) + (text->note[0] ? look_text_width(&look->detail, text->note) + 8 : 0);
    it->gap_x0 = MIN(it->picture.width, (int)fmaxf(end, row->drawn_to) + ROW_GAP_MARGIN);
    it->gap_x1 = it->picture.width;
    if (width) {
        it->gap_x1 = ((int)(row->detail_right ? row->detail_right : row->text_right) - width - ROW_GAP_MARGIN) & ~3;      // Textures begin at a multiple of 8 bytes.
    }
    if (!look->is_ground_seen || it->gap_x1 - it->gap_x0 < 2 * ROW_GAP_MARGIN) {
        it->gap_x0 = it->gap_x1 = it->picture.width;
    }
}

/** Returns false if it has to be drawn the normal way, also because there are many new ones after a jump. */
static bool draw_row_picture (look_row_t *row, const list_row_t *text) {
    color_t ground = look_active->get_row_ground ? look_active->get_row_ground(row) : look_active->row_ground;
    if (!ground.a) {
        return false;
    }
    uint32_t key = get_row_key(text, row->is_favorite, ground);
    row_picture_t *it = NULL, *oldest = &row_pictures[0];
    for (int i = 0; i < ROW_PICTURES && !it; i++) {
        row_picture_t *slot = &row_pictures[i];
        it = slot->picture.buffer && slot->key == key ? slot : NULL;
        oldest = slot->picture.buffer && slot->used < oldest->used ? slot : oldest;
    }
    float x = row->x, y = row->y;
    // With the cover in the picture, the cover itself isn't needed any more.
    bool has_cover = !look_active->has_text_rows && ((it && it->has_cover) || look_cover(text->game));
    static uint32_t last_new = 0;
    // One of them in a frame if it can wait.
    uint16_t color = look_active->has_text_rows ? 0 : color_to_packed16(look_color(text->game, text->text));
    if (it && last_new == row_frame) {
        has_cover = it->has_cover;
        color = it->color;
    }
    if (!it || it->has_cover != has_cover || it->color != color) {
        last_new = row_frame;
        it = it ? it : oldest;
        if (it->used == row_frame) {
            return false;
        }
        if (it->picture.buffer && it->key != key && ++new_rows > look_active->new_rows) {
            return false;
        }
        if (!it->picture.buffer || !canvas_begin_picture(&it->picture)) {
            return false;
        }
        it->key = key;
        it->has_cover = has_cover;
        it->color = color;
        if (look_active->is_ground_seen) {
            ground.a = 0;
        }
        canvas_fill(0, 0, row->w, row->h, ground);
        row->text_x -= x;
        row->text_right -= x;
        row->x = row->y = 0;
        row->moves = false;
        if (look_active->row) {
            look_active->row(row);
        }
        draw_row_text(row, text);
        canvas_end_picture();
        find_gap(it, row, text);
    }
    it->used = row_frame;
    const int parts[2][2] = { { 0, it->gap_x0 }, { it->gap_x1, it->picture.width } };
    for (int i = 0; i < 2; i++) {
        int from = parts[i][0], width = parts[i][1] - from;
        if (width > 0) {
            surface_t part = surface_make_sub(&it->picture, from, 0, width, it->picture.height);
            canvas_picture(&part, floorf(x + 0.5f) + from, floorf(y + 0.5f), key + has_cover + (color << 1), look_active->is_ground_seen);
        }
    }
    return true;
}

static void read_row (list_row_t *row, int index, list_get_row_t get_row, void *arg) {
    row->text[0] = row->note[0] = row->detail[0] = '\0';
    row->style = STL_DEFAULT;
    row->detail_style = STL_GRAY;
    row->bar = 0;
    row->game = -1;
    row->system = NULL;
    row->is_folder = false;
    get_row(arg, index, row);
}

// Only while a look is open
static struct {
    list_row_t rows[LIST_WINDOW_ROWS], before[LIST_WINDOW_ROWS];
    look_row_t drawn[LIST_WINDOW_ROWS];
    int kept[LIST_WINDOW_ROWS];     // The index plus one
} *lists;

bool look_lists_open (void) {
    lists = lists ? lists : calloc(1, sizeof(*lists));
    return lists != NULL;
}

void look_lists_close (void) {
    free(lists);
    lists = NULL;
}

/**
 * The rows of the list, each at its index modulo LIST_WINDOW_ROWS. While the list moves, most of them are kept for a few frames.
 * After a jump, a whole page is too much for one frame: some rows show what was in their place before, until it is their turn.
 */
static const list_row_t *get_rows (int first, int last, int count, int selected, list_get_row_t get_row, void *arg) {
    list_row_t *rows = lists->rows;
    int *kept = lists->kept;
    static bool waits[LIST_WINDOW_ROWS];    // It shows an old row
    static struct { list_get_row_t get_row; void *arg; int count, first, last, selected; } of;
    static uint32_t frame = 0;
    frame++;
    // Another order or list shows at the selected row, so that one is always read.
    list_row_t now;
    read_row(&now, selected, get_row, arg);
    list_row_t *last_now = &rows[selected % LIST_WINDOW_ROWS];
    bool is_other = kept[selected % LIST_WINDOW_ROWS] == selected + 1 && !waits[selected % LIST_WINDOW_ROWS] && (now.game != last_now->game ||
        strcmp(now.text, last_now->text) != 0 || strcmp(now.note, last_now->note) != 0 || strcmp(now.detail, last_now->detail) != 0);
    bool is_same = !is_other && frames_without_list <= 1 && of.get_row == get_row && of.arg == arg && of.count == count;
    bool is_new = frames_without_list > 1 || look_tab_for == 0.0f;     // A list that only changed keeps its details
    details = !look_active->detail_rows ? LIST_WINDOW_ROWS : is_new ? 0 : MIN(LIST_WINDOW_ROWS, details + look_active->detail_rows);
    int missing = 0;
    for (int i = first; i <= last; i++) {
        missing += kept[i % LIST_WINDOW_ROWS] != i + 1;
    }
    if (is_same && missing > ROWS_NEW) {
        list_row_t *before = lists->before;
        memcpy(before, rows, sizeof(lists->before));
        for (int i = first; i <= last; i++) {
            int old = of.first + i - first, at = i % LIST_WINDOW_ROWS;
            // The selected row looked different
            if (kept[at] != i + 1 && old <= of.last && old != of.selected) {
                rows[at] = before[old % LIST_WINDOW_ROWS];
                kept[at] = i + 1;
                waits[at] = true;
            }
        }
    }
    of.get_row = get_row;
    of.arg = arg;
    of.count = count;
    of.first = first;
    of.last = last;
    of.selected = selected;
    bool keeps = is_same && fabsf(scroll.speed) > 20.0f;
    int late = 0;
    for (int i = first; i <= last; i++) {
        int at = i % LIST_WINDOW_ROWS;
        bool is_kept = is_same && kept[at] == i + 1;
        if (i == selected || (is_kept && (waits[at] ? ++late > ROWS_NEW : keeps && (i + frame) % ROW_TEXT_FRAMES != 0))) {
            continue;
        }
        kept[at] = i + 1;
        waits[at] = false;
        read_row(&rows[at], i, get_row, arg);
    }
    kept[selected % LIST_WINDOW_ROWS] = selected + 1;
    waits[selected % LIST_WINDOW_ROWS] = false;
    *last_now = now;
    return rows;
}

void look_draw_empty (const char *text) {
    const look_t *look = look_active;
    const char *gap = strstr(text, "\n\n");
    char first[80];
    snprintf(first, sizeof(first), "%.*s", gap ? (int)(gap - text) : (int)strlen(text), text);
    const char *advice = gap ? gap + 2 : "";
    if (look->empty) {
        look->empty(first, advice);
        return;
    }
    type_t type = look->title;
    type.align = ALIGN_CENTER;
    const box_t *list = &look->list;
    int y = list->y + (list->h / 3);
    y += look_text_block(&type, look->body.color, list->x + 24, y, list->w - 48, 90, first) + 10;
    type.font = look->fact.font;
    type.spacing = 0;
    look_text_block(&type, look->fact.color, list->x + 24, y, list->w - 48, 80, advice);
}

component_rect_t look_get_grid_place (int column, int row, int width, int height, int grow) {
    const box_t *grid = &look_active->grid;
    int x = grid->x + (column * grid->w), bottom = grid->y + (row * grid->h) + height, taller = grow * height / width;
    return (component_rect_t) { x - (grow / 2), bottom - height - taller, width + grow, height + taller };
}

void look_draw_grid_tile (const look_grid_tile_t *tile, bool over) {
    if (over && tile->is_selected && !tile->is_folder && !tile->is_loading) {
        if (tile->image) {
            look_learn_color(tile->game, tile->image);
        } else {
            look_cover(tile->game);     // To know that there is none
        }
    }
    look_active->grid_tile(tile, over);
}

bool look_draws_whole_grid (void) {
    return look_active->draws_whole_grid;
}

bool look_has_grid_letter (void) {
    return look_active->draws_whole_grid || look_active->has_grid_letter;
}

void look_draw_grid_position (int selected, int count, int page, int pages) {
    look_draw_position(selected, count);
    if (pages > 1 && !look_active->draws_whole_grid) {
        const box_t *grid = &look_active->grid;
        ui_components_scrollbar_draw(VISIBLE_AREA_X1 - 5, grid->y, 5, grid->h * 3 - 4, page, pages, 1);
    }
}

void look_draw_list (int count, int selected, list_get_row_t get_row, void *arg) {
    const look_t *look = look_active;
    const box_t *list = &look->list;
    if (count <= 0) {
        return;
    }
    selected = MAX(0, MIN(selected, count - 1));
    const float height = look->row_height;
    float grow = look->selected_height ? look->selected_height - height : 0;
    if (frames_without_list > 1 || look_tab_for == 0.0f) {
        scroll.started = bar.started = false;   // Another list starts at its place
    }
    float from = scroll_to(count, selected, height, list->h, (grow / 2) + look->row_spread);
    if (look->bar_stiffness > 0.0f) {
        look_step(&bar, selected * height, look->bar_stiffness, look->bar_damping);
    } else {
        bar.value = selected * height;
    }

    int first, last;
    list_window_get(from, height, list->h, count, selected, &first, &last);
    static list_row_t art = { .game = -1 }, about = { .game = -1 };     // Next to the list
    static int about_frames = 0;
    const list_row_t *rows = get_rows(first, last, count, selected, get_row, arg);
    const list_row_t *now = &rows[selected % LIST_WINDOW_ROWS];
    look_cover(now->game);      // This one first
    step_motion(now->game >= 0 ? now->game : -2 - selected, selected > last_selected ? 1 : -1);
    // While the button is held, the selected row glides with the list, until it is at its place again.
    static bool glides = false;
    bool did_glide = glides;
    glides = look->bar_stiffness > 0.0f && !look->bar_over_text && (is_rushing || (glides && fabsf(bar.value - (selected * height)) >= 1.0f));
    if (glides && !did_glide && abs(selected - last_selected) == 1) {
        bar.value = last_selected * height;     // Where it was drawn last
    }
    last_selected = selected;
    look_covers_wait(is_rushing);

    folder.is_known = folder.is_known && folder.library == library_index_count();
    if (!folder.is_wanted) {
        folder.path[0] = '\0';
        folder.is_known = false;
    } else if (!folder.is_known && still_for > 0.15f) {
        look_into_folder();
    }
    folder.is_wanted = false;
    if (!look->art_first || frames_without_list > 1) {
        art = about = *now;     // Also in the first frame of the list
    } else if (!is_rushing) {
        // The art comes in one frame and the text, which takes a while to lay out, in the ones after it.
        art = *now;
        if (still_frames > 0 && (about.game != now->game || strcmp(about.text, now->text) != 0)) {
            about_frames = 0;
        }
        about = still_frames > 0 ? *now : about;
    }

    if (look->art_first) {
        draw_list_art(&art);
    }
    clip_to_list();
    redraw_list_at_once();
    area_t bar_area = look_area(list->x, list->y + bar.value - from, list->w, height);
    if (!look->row && look->selection && !look->bar_over_text) {
        look->selection(bar_area, bar.speed);
    }
    look_row_t *drawn = lists->drawn;
    static const list_row_t *texts[LIST_WINDOW_ROWS];
    static bool has_picture[LIST_WINDOW_ROWS];      // Only the text on the bar is missing.
    bool is_moving = fabsf(scroll.speed) > 20.0f || fabsf(bar.speed) > 20.0f;
    int drawn_count = 0;
    row_frame++;
    if (look->row_ground.a || look->get_row_ground) {
        make_row_pictures(list->w, height);
    }
    // The first frame of a list has the whole screen to draw.
    new_rows = frames_without_list > 1 ? look->new_rows : 0;
    frames_without_list = 0;
    // The selected one comes last, because it can be larger. Otherwise the order stays, so that only what changes is drawn again.
    for (int i = first; i <= last + !look->bar_over_text; i++) {
        if (i == selected && !look->bar_over_text && (!glides || fabsf(bar.value - (selected * height)) < height / 2)) {
            continue;
        }
        int index = i <= last ? i : selected;
        const list_row_t *text = &rows[index % LIST_WINDOW_ROWS];
        bool on = index == selected && (look->bar_over_text || i > last), is_name = abs(index - selected) > details;
        float away = on ? 0.0f : fmaxf(-1.0f, fminf(1.0f, index - (bar.value / height)));
        float y = (on && glides ? bar.value : index * height) - from + (away * (look->row_spread + (grow / 2)));
        if (y + height < 4 || y > list->h - 4) {
            continue;
        }
        float out = on ? lift.value : 0.0f;
        look_row_t row = {
            .x = list->x, .y = list->y + y - (grow * out / 2), .w = list->w, .h = height + (grow * out),
            .out = out, .bar = is_name ? 0.0f : text->bar, .game = text->game, .name = text->text, .selected = on, .is_folder = text->is_folder,
            .moves = fabsf(scroll.speed) > 20.0f,
            .text_x = list->x + look->row_indent, .text_right = list->x + list->w - look->row_indent,
            .color = on && !look->bar_over_text ? look->row_selected_color : look->row_text.color,
            .detail_color = look->detail.color, .is_favorite = look_is_favorite(text->game),
            .hide_detail = is_name, .hide_note = is_name,
        };
        bool is_under_bar = look->bar_over_text && row.y < bar_area.y1 && row.y + row.h > bar_area.y0;
        bool is_plain = !on && !is_under_bar;
        look_row_t plain = row;
        plain.selected = false;
        if (is_plain && !is_name && draw_row_picture(&plain, text)) {
            continue;
        }
        if (look->row) {
            look->row(&row);
        }
        // After it, so that nothing the look draws for a row can cover the name.
        bool is_drawn = !is_plain && !is_name && look->bar_over_text && is_moving && draw_row_picture(&plain, text);
        if (!look->bar_over_text) {
            draw_row_text(&row, text);
        } else if (drawn_count < LIST_WINDOW_ROWS) {
            drawn[drawn_count] = row;
            has_picture[drawn_count] = is_drawn;
            texts[drawn_count++] = text;
        }
    }
    if (look->bar_over_text) {
        // Texts are drawn faster when nothing else comes between them.
        for (int i = 0; i < drawn_count; i++) {
            if (!has_picture[i]) {
                draw_row_text(&drawn[i], texts[i]);
            }
        }
        look->selection(bar_area, bar.speed);
        if (area_intersect(&rows_clip, &bar_area)) {
            clip_rows();
            for (int i = 0; i < drawn_count; i++) {
                if (drawn[i].y < rows_clip.y1 && drawn[i].y + drawn[i].h > rows_clip.y0) {
                    drawn[i].color = drawn[i].detail_color = look->row_selected_color;
                    drawn[i].selected = true;
                    draw_row_text(&drawn[i], texts[i]);
                }
            }
        }
    }
    canvas_reset_clip();

    if (!look->art_first) {
        draw_list_art(&art);
    }
    now = &about;
    // What the folder before had stays until this one is looked through.
    static bool is_empty = false;
    bool is_menu = now->is_folder && strcasecmp(folder.path, "menu/") == 0;
    is_empty = now->is_folder && !is_menu && (folder.is_known ? folder.count == 0 : is_empty);
    bool has_about = !is_empty || !look->hides_empty_about;
    if (has_about) {
        draw_about_panel(&look->list_about);
    }
    box_t about_box = look->list_about;
    about_box.h -= look_slip_height();
    // The text comes after the rest: the title one frame later, and the hook after that.
    static struct { int game; char detail[sizeof(now->detail)]; bool has_hook; } text = { .game = -1 };
    if (now->game < 0 || text.game < 0 || text.game >= library_index_count() || still_frames > 0 || look->art_first) {
        text.game = now->game;
        text.has_hook = look->art_first ? about_frames++ > 0 : still_frames >= (is_rushing ? RUSH_FRAMES : 2);
        strcpy(text.detail, now->detail);
    }
    if (now->game >= 0) {
        const library_game_t *info = library_index_get(text.game);
        char facts[48];
        look_format_facts(facts, sizeof(facts), text.game);
        const char *hook = text.has_hook ? library_index_text(info->hook) : "";
        if (look->name_only_in_row) {
            draw_about(&about_box, NULL, "", facts, library_index_text(info->genres), "", "", hook);
        } else {
            draw_about(&about_box, &look->title, library_index_text(info->title), facts, "", text.detail, "", hook);
        }
    } else if (has_about) {
        const char *inside = !is_menu ? describe_folder() : look->menu_folder ? look->menu_folder : "Files of this menu";
        const char *system = now->system && !now->is_folder ? now->system->name : "", *note = now->note;
        if (system[0] && strncmp(note, now->system->short_name, strlen(now->system->short_name)) == 0) {
            note += strlen(now->system->short_name);        // The list has it because its games are from more than one system.
            note += *note == ' ';
        }
        if (look->name_only_in_row) {
            draw_about(&about_box, NULL, "", system, "", now->is_folder ? inside : "", "", "");
        } else {
            draw_about(&about_box, &look->title, now->text, note, system, now->is_folder ? inside : now->detail, "", "");
        }
    }
    if (look->rest && count * height < list->h) {
        look->rest(look_area(list->x, list->y + (count * height) + grow, list->w, list->h - (count * height) - grow));
    }
    look_draw_position(selected, count);
}

bool look_draw_music (const char *name, float progress, bool is_playing) {
    static float angle = 0.0f;
    if (!look_active || !look_active->music) {
        return false;
    }
    angle = fmodf(angle + (is_playing ? look_dt * 2.4f : 0.0f), 2.0f * (float)M_PI);
    look_active->music(name, progress, angle);
    return true;
}

void look_draw_letter (char letter) {
    if (look_active->letter) {
        look_active->letter(letter);
    }
}

static void draw_shelf (const look_shelf_t *shelf, int y, bool selected) {
    const look_t *look = look_active;
    char position[16] = "";
    if (shelf->count > 0) {
        snprintf(position, sizeof(position), "%d/%d", shelf->selected + 1, shelf->count);
    }
    int color = selected ? look->heading_selected_color : look->heading.color;
    int width = look_text_width(&look->heading, shelf->title), more = look_text_width(&look->heading, position);
    if (look->shelf) {
        look->shelf(y, selected, width + more + 34);
    }
    look_text(&look->heading, color, look->heading_x, y + look->heading_base, 440, shelf->title);
    look_text(&look->heading, color, look->heading_x + width + 14, y + look->heading_base, more + 2, position);
}

bool look_draw_player (const look_player_t *player) {
    if (!look_active || !look_active->player) {
        return false;
    }
    look_active->player(player);
    return true;
}

void look_draw_shelves (const look_shelf_t *shelves, int count, int first, int selected) {
    const look_t *look = look_active;
    if (look->shelves) {
        look->shelves(shelves, count, first, selected);
        return;
    }
    const look_shelf_t *now = selected >= first && selected < first + count ? &shelves[selected - first] : NULL;
    int game = now && now->count > 0 ? now->games[now->selected] : -1;
    look_cover(game);
    step_motion(game, 1);
    for (int i = 0; i < count; i++) {
        draw_shelf(&shelves[i], look->shelf_y + (i * look->shelf_height), first + i == selected);
    }
    // The selected one comes last, because it is larger.
    for (int i = 0; look->tile && i < 2 * count * TILES; i++) {
        const look_shelf_t *shelf = &shelves[(i / TILES) % count];
        int row = (i / TILES) % count, start = (shelf->selected / TILES) * TILES, k = start + (i % TILES);
        bool on = first + row == selected && k == shelf->selected;
        if (k >= shelf->count || on != (i >= count * TILES)) {
            continue;
        }
        const char *name = library_index_text(library_index_get(shelf->games[k])->title);
        look->tile(&(look_art_t) {
            .game = shelf->games[k], .name = name, .cover = look_cover(shelf->games[k]), .color = look_color(shelf->games[k], name),
            .x = 107 + ((k - start) * 142), .y = look->shelf_y + (row * look->shelf_height) + look->tile_y, .w = 130,
            .kick = (((k * 7) % 5) - 2) * 0.5f,
        }, on ? lift.value : 0.0f, on);
    }
    const box_t *about = &look->discover_about;
    draw_about_panel(about);
    if (game >= 0) {
        const library_game_t *info = library_index_get(game);
        char facts[48];
        look_format_facts(facts, sizeof(facts), game);
        int width = look_text_width(&look->fact, facts) + 2;
        const char *title = library_index_text(info->title);
        // Next to a long title there is no room for the facts.
        bool is_long = look_text_width(&look->title, title) > about->w - width - 12;
        look_text(&look->title, look->title.color, about->x, about->y + 16, about->w - (is_long ? 0 : width + 12), title);
        look_text(&look->fact, look->fact.color, about->x + about->w - width, about->y + (is_long ? 36 : 16), width, facts);
        const char *hook = library_index_text(info->hook);
        int room = about->w - (is_long ? width + 12 : 0);
        if (look_text_width(&look->body, hook) <= room) {
            look_text(&look->body, look->body.color, about->x, about->y + 36, room, hook);
        }
    } else if (now) {
        look_text(&look->title, look->title.color, about->x, about->y + 16, about->w, now->nothing);
        look_text(&look->body, look->body.color, about->x, about->y + 36, about->w, now->nothing_more);
    }
}

/** Its buttons and how to save, because there is nothing else to say about it. */
static void draw_about_emulated (const box_t *box, const look_game_t *game, const char *played) {
    const look_t *look = look_active;
    int y = box->y, bottom = box->y + box->h;
    if (!look->game_title.w) {
        const type_t *type = look_text_width(&look->big_title, game->title) > box->w ? &look->title : &look->big_title;
        y += look_text_block(type, look->big_title.color, box->x, y, box->w, box->h / 3, game->title) + look->fact_gap;
    }
    if (game->problem) {
        look_text_block(&look->body, look->fact.color, box->x, y + look->body_gap, box->w, bottom - y, game->problem);
        return;
    }
    const char *never = look->never_started ? look->never_started : look->never_played;
    y += look_text_block(&look->fact, look->fact.color, box->x, y, box->w, 48, played[0] ? played : never);
    int keys = game->keys ? look_draw_key_table(game->keys, 0, 0, box->w, 0, true) : 0;
    box_t note = look->game_note;
    if (game->chosen[0] && bottom - y - keys > (note.w ? 24 : 96)) {
        y += look_text_block(&look->fact, look->fact.color, box->x, y, box->w, 30, game->chosen);
    }
    if (look->session_height) {
        look_rect((area_t) { box->x, y + 3, box->x + box->w, y + 5 }, look->colors[look->session.color]);
        y += 8;
    }
    if (keys) {
        look_draw_key_table(game->keys, box->x, y + 2, box->w, look->big_title.color, false);
        y += keys + 2;
    }
    if (note.w) {
        note.y = look->buttons.y + (game->button_count * (BUTTONS_HEIGHT / BUTTONS_MAX)) + 6;
    } else {
        note = (box_t) { box->x, y + look->body_gap, box->w, bottom - y - look->body_gap };
    }
    look_text_block(&look->body, look->body.color, note.x, note.y, note.w, note.h, game->text);
}

/** The last play sessions at the end of the box, or where the game was suspended. Returns their height. */
static int draw_sessions (const box_t *box, const char *sessions, const char *place) {
    const look_t *look = look_active;
    if (!sessions && !place[0]) {
        return 0;
    }
    int count = 0;
    for (const char *at = place[0] ? "" : sessions; (at = strchr(at, '\n')) != NULL; at++) {
        count++;
    }
    count = MIN(count, box->h > 200 ? 2 : 1);
    if (!look->session_height || (count == 0 && !place[0] && !look->never_played)) {
        return 0;
    }
    type_t type = look->fact;
    type.color = look->session.color;
    const char *text = NULL;
    int text_height = 0;
    if (count == 0) {
        text = place[0] ? place : look->never_played_by_you && players_shown_name() ? look->never_played_by_you : look->never_played;
        count = 1;
        if (look_text_width(&type, text) > box->w - 2) {
            text_height = look_text_block(&type, type.color, -1, 0, box->w - 2, box->h / 2, text);
        }
    }
    int height = (text_height ? text_height : count * look->session_height) + 8, y = box->y + box->h - height;
    look_rect((area_t) { box->x, y, box->x + box->w, y + 2 }, look->colors[look->session.color]);
    if (text_height) {
        look_text_block(&type, type.color, box->x + 2, y + 6, box->w - 2, box->h / 2, text);
        return height;
    }
    if (text) {
        look_text(&type, type.color, box->x + 2, y + look->session_height, box->w - 2, text);
        return height;
    }
    type_t right = look->session;
    right.align = ALIGN_RIGHT;
    for (int i = 0; i < count; i++) {
        char date[16], length[24];
        size_t date_length = strcspn(sessions, "\t"), time_length = strcspn(sessions + date_length + 1, "\n");
        snprintf(date, sizeof(date), "%.*s", (int)date_length, sessions);
        snprintf(length, sizeof(length), "%.*s", (int)time_length, sessions + date_length + 1);
        sessions += date_length + time_length + 2;
        // Stamped by hand
        int base = y + ((i + 1) * look->session_height) + (i & 1 ? 2 : 0);
        look_text(&look->session, look->session.color, box->x + 2, base, box->w / 2, date);
        look_text(&right, look->session.color, box->x + (box->w / 2), base - (i & 1), (box->w / 2) - 2, length);
    }
    return height;
}

component_rect_t look_draw_game (const look_game_t *game) {
    const look_t *look = look_active;
    char facts[48] = "", kind[128] = "";
    const char *hook = game->text ? game->text : "", *played = game->played;
    char genre[24];
    snprintf(genre, sizeof(genre), "%s", game->genre ? game->genre : "");
    if (game->game >= 0) {
        const library_game_t *info = library_index_get(game->game);
        const char *genres = library_index_text(info->genres), *developer = library_index_text(info->developer);
        look_format_facts(facts, sizeof(facts), game->game);
        snprintf(genre, sizeof(genre), "%.*s", (int)strcspn(genres, ",/"), genres);
        snprintf(kind, sizeof(kind), "%s%s%s", look->sign ? "" : look->game_name ? genre : genres, developer[0] && (look->sign || genres[0]) ? (look->sign ? "By " : " by ") : "", developer);
        hook = library_index_text(info->hook);
    }
    // Opened from the grid, its cover was never loaded for the library.
    if (game->game >= 0 && game->art && !game->is_photo && surface_get_format(game->art) == FMT_RGBA16) {
        look_learn_color(game->game, game->art);
    }
    step_motion(game->game, 1);
    if (look->sign) {
        look->sign(genre, game->is_favorite);
    }
    component_rect_t photo = { 0 };
    surface_t cropped;
    cartridge = game->cartridge;
    if (game->is_photo && game->art && !look->game_name) {
        photo = draw_photo(&look->game_art, game->art);
    } else if (game->is_photo && game->art) {
        // The name is printed over the art, so a picture gets the same place.
        cropped = crop_photo(game->art);
        draw_art(&look->game_art, game->game, game->title, false, &cropped, LOOK_GAME);
    } else {
        draw_art(&look->game_art, game->game, game->title, false, game->art, LOOK_GAME);
    }
    cartridge = CARTRIDGE_OWN;
    box_t about = look->game_about, buttons = look->buttons;
    int step = MIN(buttons.h, BUTTONS_HEIGHT / BUTTONS_MAX);    // One can appear while the page is open
    if (game->is_emulated && !look->game_note.w) {
        // It has three buttons at most, and more text.
        about.h += 2 * step;
        buttons.y += 2 * step;
    }
    draw_about_panel(&about);
    const box_t *big = &look->game_title;
    if (look->game_name) {
        look->game_name(game);
    } else if (big->w) {
        // On its own, from the lower edge up
        const type_t *fits = fitting(&look->big_title, big->w, game->title);
        int y = big->y + big->h - look_text_block(fits, look->big_title.color, -1, 0, big->w, big->h, game->title);
        look_text_block(fits, STL_DARK, big->x + 3, y + 3, big->w, big->h, game->title);
        look_text_block(fits, look->big_title.color, big->x, y, big->w, big->h, game->title);
    }
    const char *place = game->place ? game->place : "";
    int sessions = draw_sessions(&about, game->sessions, place);
    about.h -= sessions;
    if (sessions ? !place[0] : place[0]) {
        played = place;     // Said there already, or not said yet
    }
    if (game->is_emulated) {
        draw_about_emulated(&about, game, played);
    } else {
        draw_about(&about, big->w ? NULL : &look->big_title, game->title, facts, kind, played, game->chosen, hook);
    }

    for (int i = 0; i < game->button_count; i++) {
        bool on = i == game->button_selected;
        area_t area = look_area(buttons.x, buttons.y + (i * step), buttons.w, step - 5);
        if (look->button) {
            look->button(area, on);
        }
        int color = on ? look->button_selected_color : look->button_text.color;
        look_text(&look->button_text, color, buttons.x + 8, area.y0 + ((step - 5) / 2) + look->row_base, buttons.w - 16, game->buttons[i]);
    }

    if (photo.width) {
        return photo;
    }
    const surface_t *art = game->art ? game->art : look_cover(game->game);
    float width = art_width(&look->game_art, art);
    float height = art ? width * art->height / art->width : width * 0.72f;
    return (component_rect_t) { look->game_art.x - (width / 2), look->game_art.y - height, width, height };
}
