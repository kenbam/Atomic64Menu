/**
 * @file look_draw.h
 * @brief What the looks draw with, next to canvas.h
 * @ingroup menu
 */

#ifndef LOOK_DRAW_H__
#define LOOK_DRAW_H__

#include "look_table.h"

/** @brief The active look, NULL for Classic. */
extern const look_t *look_active;

/** @brief Seconds since the last frame. */
extern float look_dt;

/** @brief Seconds since another tab opened, 0 in its first frame. */
extern float look_tab_for;

typedef struct { float value, speed; bool started; } spring_t;

/** @brief Move towards the target. The first time it is there at once. Stops when it is close. */
void look_step (spring_t *spring, float target, float stiffness, float damping);

/* Colors */
color_t look_mix (color_t a, color_t b, float t);
float look_luma (color_t color);
uint32_t look_hash (const char *text);

/** @brief The cover of a game in the library, NULL if there is none or it isn't loaded yet. */
surface_t *look_cover (int game);

/** @brief Free all covers. The RSP has to be done with them. */
void look_covers_free (void);

/** @brief Free the oldest cover that is not on the screen. The memory is back a frame later. Returns false if there is none. */
bool look_cover_free_oldest (void);

/** @brief Free the covers that weren't drawn lately. */
void look_covers_trim (void);

#define COVERS_KEEP_FREE    (768 * 1024)    /**< Memory that is left for other things when covers are loaded */

/** @brief The color that stands out on the cover, or one made from the name. */
color_t look_color (int game, const char *name);

/** @brief Whether look_color() is the one of the cover, which is kept when the cover isn't. */
bool look_has_cover_color (int game);

/** @brief Whether covers or the page of the selected game are still being read. What moves only for show can wait for it. */
bool look_is_busy (void);
/** @brief The same from a picture of the front, and look_color() knows it from then on. It takes a few milliseconds if it is new. */
color_t look_learn_color (int game, const surface_t *front);

/** @brief One of look_t.images, or NULL. */
const surface_t *look_image_get (int index);

/** @brief "1998, 1-4 players" */
void look_format_facts (char *out, size_t size, int game);

/* Text. All of it is laid out once and kept. */

/** @brief One line, cut with "…". `y` is the lower edge of the letters. Returns the width. */
int look_text (const type_t *type, int color, float x, float y, int width, const char *text);

/** @brief The note is in the detail color behind the text, and always complete. */
int look_text_note (const type_t *type, int color, float x, float y, int width, const char *text, const char *note);

/** @brief Several lines from the top `y` down. Returns the height, with x < 0 without drawing. */
int look_text_block (const type_t *type, int color, float x, float y, int width, int height, const char *text);

/** @brief The same for a sentence that says nothing when its end is missing: without room for all of it, nothing is drawn. */
int look_text_whole (const type_t *type, int color, float x, float y, int width, int height, const char *text);

/** @brief A name in the middle of a label. Long words are broken. Without room for all of them, the first words are drawn. */
void look_text_label (const type_t *type, int color, area_t area, int line_height, const char *text);

/** @brief Width of one line, and whether it would be cut. */
int look_text_width (const type_t *type, const char *text);

/** @brief Get the memory for the text of a look. Returns false if there is none. */
bool look_text_open (void);

/** @brief Free it again, with all text. */
void look_text_close (void);

/** @brief Free the text that wasn't used for a while, or all of it. */
void look_text_free (bool all);

/* Shapes. Positions are rounded to whole pixels where nobody sees it. */
area_t look_area (float x, float y, float w, float h);
void look_rect (area_t area, color_t color);
void look_glass (area_t area, color_t color);

/** @brief A shadow of `alpha` in the area `a`, which goes further right and down than what is drawn over it. Only what shows is drawn. */
void look_shadow (area_t a, area_t over, int alpha);

/** @brief Four corners as x and y, clockwise, each with its color. */
void look_quad (const float corners[8], const color_t colors[4]);

/** @brief A gradient from top to bottom. */
void look_gradient (area_t area, color_t top, color_t bottom);

/** @brief An intensity picture (I4, IA4, I8, IA8) in two colors, repeated or stretched over the area. */
void look_tint (const surface_t *image, area_t area, bool repeat, color_t dark, color_t light);

/** @brief The same, but it can leave out what is covered by something that is drawn next. Blending what nobody sees takes the RDP a long time. */
void look_tint_around (const surface_t *image, area_t area, area_t covered, color_t dark, color_t light);

/** @brief A soft light: the picture says how much of the color. */
void look_light (const surface_t *image, area_t area, color_t color);

/** @brief A part of a cartridge, in hundredths of its size. `repeat` parts are `step` apart, from the top down. */
typedef struct {
    enum { PLATE_BODY, PLATE_RIB, PLATE_ARROW, PLATE_LABEL } kind;
    uint8_t x0, y0, x1, y1, repeat, step;
} look_plate_t;

/** @brief The body comes first and the label last. */
typedef struct {
    const look_plate_t *plates;
    int count;
    float height;           /**< For a width of 1 */
    color_t body, strip;    /**< The strip is along the top of the label. */
} look_shape_t;

const look_shape_t *look_cartridge_shape (cartridge_t cartridge);

/** @brief In a tile of the grid. The selected one is larger, but its label would jump if the cartridge grew too. */
float look_cartridge_grid_width (cartridge_t cartridge);

/** @brief All that look_draw_cartridge() draws for it. */
area_t look_cartridge_area (const look_art_t *art);

/** @brief A box with a cover in 3D. Without a cover it has a plain front. x and y are the middle. */
void look_box (const surface_t *cover, color_t color, float x, float y, float width, float yaw, float pitch, float roll);

/** @brief Get the memory for the lists of a look. Returns false if there is none. */
bool look_lists_open (void);

/** @brief Free it again. */
void look_lists_close (void);

/** @brief Free the pictures of the rows. The RSP has to be done with them. */
void look_rows_free (void);

/** @brief The part of their memory that covers may count as free, because a page gets it back right away. */
int look_rows_memory (void);

/** @brief In a drawing function, in fill mode: the part of the rectangle that is in the clip. See canvas_custom(). */
void look_fill (int x0, int y0, int x1, int y1, color_t color, const area_t *clip);

/** @brief Whether to load covers now. Not while a list rushes by. */
void look_covers_wait (bool wait);

/** @brief Free the pictures of the rows if there was no list for a while. */
void look_rows_poll (bool is_page);

/** @brief Whether the game is one of the favorites. Known a moment after the look was loaded. */
bool look_is_favorite (int game);
/** @brief How much of the lower end of list_about the note covers now */
int look_slip_height (void);
/** @brief Put the note away, somebody goes on */
void look_take_slip (void);
/** @brief Whether look_cover() will have a cover soon. Without one, or when that takes long, the name can be drawn. */
bool look_cover_is_coming (int game);
/** @brief How often a game was started */
int look_play_count (void);

/** @brief At the right of the controls, instead of the clock. */
void look_draw_position (int selected, int count);

#endif /* LOOK_DRAW_H__ */
