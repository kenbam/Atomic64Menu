/**
 * @file look_internal.h
 * @brief Test build: what the three looks share
 * @ingroup menu
 */

#ifndef LOOK_INTERNAL_H__
#define LOOK_INTERNAL_H__

#include <libdragon.h>

#include "library_index.h"
#include "look.h"
#include "scene3d.h"
#include "ui_components.h"
#include "utils/utils.h"

enum {
    F_FIRST = 10,
    F_ANTON26 = F_FIRST, F_ANTON40, F_ANTON60, F_BARLOW17, F_BARLOW20, F_BARLOWB22,
    F_ROUND15, F_ROUND17, F_ROUND24, F_HAND22, F_PASSION21, F_PASSION30, F_ALFA16, F_COUNT
};
enum { C_WHITE, C_DARK, C_DIM, C_INK, C_RED, C_YELLOW };

typedef struct { float value, speed; bool started; } spring_t;

typedef enum { LOOK_LIST, LOOK_DISCOVER, LOOK_GAME } look_screen_t;
typedef struct { int16_t x, y, w, h; } area_t;
typedef struct { int16_t x, y, width; } art_t;
typedef struct { uint8_t font, color; rdpq_align_t align; bool upper; int8_t spacing; } type_t;

/** A row that is being drawn. The look can move it and choose the color of its text. */
typedef struct {
    float x, y, w, h;
    float out;      /**< How far the selected row has come out, 0 to 1 */
    int color;
    int has_art;    /**< Width at the right that the text has to leave free */
} row_look_t;

/** @brief All that makes a look: shapes, then places, texts and motion. Shapes that are NULL are not drawn. */
typedef struct {
    void (*background) (look_screen_t screen, color_t color);
    void (*tab) (float x, float y, float w, float h, bool on);
    void (*tab_selected) (float x, float y, float w, float h);
    void (*row) (row_look_t *row, int game, const char *name, bool on);     /**< Or `selection`, a bar behind the rows */
    void (*selection) (float x, float y, float w, float h, float speed);
    void (*button) (float x, float y, float w, float h, bool on);
    void (*key) (float x, float y, color_t color);
    void (*panel) (const area_t *area);
    void (*shelf) (int y, bool on);
    void (*art) (const surface_t *cover, color_t color, float x, float y, float width, float turn, float kick);
    void (*tile) (const surface_t *cover, color_t color, float x, float y, float lift, bool on, int index);
    bool art_first;     /**< The art is below the list */

    area_t game_title;  /**< The title of the game page grows up from the bottom of this area, if it is set */
    area_t tabs, list, list_about, discover_about, game_about, buttons;
    art_t list_art, game_art;
    int16_t tab_widths[5];
    int16_t row_spread; /**< Rows next to the selected one make room */
    int16_t tab_gap, tab_base, row_height, row_indent, row_base, row_overhang, fact_gap, body_gap, heading_base, tile_y, key_base;
    float bar_stiffness, bar_damping;
    type_t tab_text, row_text, row_selected_text, title, big_title, fact, body, heading, button_text, action_text;
    uint8_t tab_on, row_on, quiet, button_on, heading_colors[2];
} look_t;

extern const look_t look_atomic, look_store, look_poster;
extern float look_dt;
extern float look_time;

void *look_asset (const char *name);
color_t look_mix (color_t a, color_t b, float t);
float look_luma (color_t c);
uint32_t look_hash (const char *s);
surface_t *look_cover (int game);
color_t look_color (int game, const char *name);
int look_entry_game (menu_t *menu, int index);
void look_step (spring_t *s, float target, float stiffness, float damping);
float look_scroll (spring_t *scroll, int count, int selected, float row, float height);
void look_text (int font, int color, rdpq_align_t align, float x, float y, int width, const char *text);
void look_textf (int font, int color, rdpq_align_t align, float x, float y, int width, const char *format, ...) __attribute__((format(printf, 7, 8)));
int look_text_wrap (int font, int color, rdpq_align_t align, float x, float y, int width, int height, int spacing, const char *text);
int look_width (int font, const char *text);
void look_rect (float x0, float y0, float x1, float y1, color_t color);
void look_glass (float x0, float y0, float x1, float y1, color_t color);
void look_quad (const float p[8], color_t a, color_t b, color_t c, color_t d);
void look_image (const surface_t *image, float x, float y, float width, float height, float angle);
void look_tint (const surface_t *image, float x, float y, float sx, float sy, color_t dark, color_t light);
void look_box (const surface_t *image, color_t color, float x, float y, float width_px, float yaw, float pitch, float roll);
void look_facts (int game, char *out, size_t size);
void look_kind (int game, char *out, size_t size);

color_t look_fade_to (color_t color);

void look_screen_list (const look_t *look, menu_t *menu);
void look_screen_discover (const look_t *look, const look_row_t *rows, int count, int selected);
void look_screen_game (const look_t *look, int game);

#endif /* LOOK_INTERNAL_H__ */
