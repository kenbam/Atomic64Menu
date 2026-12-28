/**
 * @file canvas.h
 * @brief Drawing that skips what is already on the screen
 *
 * Views draw everything in every frame. Between canvas_begin and canvas_show the calls are only
 * noted down. canvas_show compares them with what the framebuffer already shows, and lets the RDP
 * draw the areas that changed. Without canvas_begin the functions draw at once.
 *
 * Don't call rdpq functions between canvas_begin and canvas_show. Use canvas_custom for them.
 *
 * @ingroup menu
 */

#ifndef CANVAS_H__
#define CANVAS_H__

#include <libdragon.h>

#include "damage.h"
#include "fonts.h"

/** @brief Call it once, before the first frame. With an Expansion Pak it takes the memory for a third framebuffer and the background. */
void canvas_init (void);

/**
 * @brief Use these instead of display_try_get and display_get.
 *
 * canvas_show() keeps a framebuffer that would only repeat what is on the screen, and it goes to whoever asks next.
 * libdragon shows them in the order it gave them out, so nothing else would get on the screen before that one.
 */
surface_t *canvas_try_get_display (void);
surface_t *canvas_get_display (void);

/** @brief Use instead of rdpq_attach. */
void canvas_begin (surface_t *display);

/** @brief Use instead of rdpq_detach_show. */
void canvas_show (void);

/** @brief Call this at the start of the next canvas_show, to draw what comes last. Only once. */
void canvas_before_show (void (*function) (void));

/**
 * @brief What was drawn so far rarely changes. With enough memory it is kept as one picture.
 *
 * @param is_fast It is as fast to draw as to copy. While all of it changes, it is drawn directly.
 */
void canvas_end_background (bool is_fast);

/** @brief The way things look changed: draw everything again. */
void canvas_forget (void);

/** @brief Between two frames: give back the 600 KB with the background, or allow to use them again. */
void canvas_keep_background (bool keep);

bool canvas_has_background (void);

#ifdef FEATURE_PERF_TRACE
/** @brief Log how many frames were drawn, and how many of them directly, without blocks. */
void canvas_log_frames (void);
#endif

/**
 * @brief Between two frames: take the buffer of the background, which is as large as the screen, for something that covers the screen.
 *
 * It is empty if there is none. Give it back with canvas_return_background().
 */
surface_t canvas_borrow_background (void);
void canvas_return_background (surface_t lent);

/** @brief Whether canvas_alloc_picture() may use the buffer of the background. */
void canvas_lend_to_pictures (bool lend);

/**
 * @brief Between two frames: as surface_alloc(), for a picture that covers the screen.
 *
 * Freed pictures leave pieces that are a few bytes too small for the next one. If there is no other piece,
 * the picture gets the buffer of the background, and the next one of that size that is freed gives it back.
 */
surface_t canvas_alloc_picture (uint32_t width, uint32_t height);
void canvas_free_picture (surface_t *picture);

/** @brief Call it after each frame, for the ones that were drawn without a canvas. */
void canvas_check_frame (const surface_t *display);

/**
 * @brief Call it before a block is freed with rdpq_call_deferred, if it can be the last one that ran.
 *
 * The RSP writes what comes after a block into the rest of the memory of that block. rspq_wait() ends that too.
 */
void canvas_leave_block (void);

/** @brief As rdpq_call_deferred, but also waits for the frame that is being noted down. */
void canvas_call_deferred (void (*function) (void *), void *arg);

/** @brief Draw only inside this area until canvas_reset_clip. */
void canvas_set_clip (int x0, int y0, int x1, int y1);
void canvas_reset_clip (void);

void canvas_fill (int x0, int y0, int x1, int y1, color_t color);

/** @brief A color with alpha over what is there. */
void canvas_blend (int x0, int y0, int x1, int y1, color_t color);

/** @brief An opaque image, without scaling if parms is NULL. */
void canvas_image (const surface_t *image, float x, float y, const rdpq_blitparms_t *parms);

/** @brief As much of an image as fits in the area, from this position in it. Without scaling. */
void canvas_image_part (const surface_t *image, area_t area, int s, int t);

/** @brief As rdpq_text_printn with the menu's font. */
void canvas_text (const rdpq_textparms_t *parms, float x, float y, const char *text, int length);

/**
 * @brief One line of text, cut with "…" if it is too long. "$" and "^" have no meaning in it.
 *
 * @param note Gray text behind it, or NULL.
 */
void canvas_line (menu_font_style_t style, rdpq_align_t align, int x, int y, int width, const char *text, const char *note);

/** @brief As rdpq_paragraph_render. With `free_after`, the canvas frees the paragraph. */
void canvas_paragraph (rdpq_paragraph_t *paragraph, float x, float y, bool free_after);

/**
 * @brief Laid-out text of a look, up to 256 characters. The caller keeps it until after canvas_show.
 *
 * It is drawn together with the text before and after it.
 *
 * @param hash Differs when the text or its font differ.
 */
void canvas_label (const rdpq_paragraph_t *paragraph, uint32_t hash, float x, float y);

/**
 * @brief Any other drawing.
 *
 * @param area Nothing outside of it is drawn.
 * @param draw Gets a copy of the data and the part of the area to draw. It has to set the RDP mode.
 *             In fill and copy mode, only draw rectangles inside of that part. The scissor isn't enough: the console
 *             leaves out most of a rectangle that begins left of it. In copy mode the RDP hangs. Emulators don't show this.
 * @param data Has to differ when the pixels differ.
 */
typedef void canvas_draw_t (const void *data, const area_t *clip);
void canvas_custom (area_t area, canvas_draw_t *draw, const void *data, size_t size);

/**
 * @brief Copy mode for a canvas_custom function. Copy only what is in the part.
 *
 * The scissor doesn't cut the left side, because with one that doesn't begin at 0 the RDP of a console can hang.
 * Call rdpq_sync_pipe after the last copy, so that the next scissor doesn't move while the RDP still copies.
 */
void canvas_set_copy_mode (const area_t *part, bool see_through);

#ifdef FEATURE_PERF_TRACE
/** @brief For tests: draw every pixel of every frame. */
extern bool canvas_draws_everything;
#endif

/**
 * @brief Draw into a picture in place of the screen, up to canvas_end_picture.
 *
 * For something that is expensive to draw and shown in many frames. Call it between canvas_begin and canvas_show.
 *
 * @return false if there is no room to do it now
 */
bool canvas_begin_picture (surface_t *picture);
void canvas_end_picture (void);

/**
 * @brief Show such a picture.
 *
 * @param hash What is in it. The pixels can't be compared, because the RDP may not have drawn them yet.
 * @param see_through Without the parts that were only filled with a color with alpha 0
 */
void canvas_picture (const surface_t *picture, int x, int y, uint32_t hash, bool see_through);

#endif /* CANVAS_H__ */
