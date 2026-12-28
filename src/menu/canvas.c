/**
 * @file canvas.c
 * @brief Drawing that skips what is already on the screen
 * @ingroup menu
 */

#include <malloc.h>
#include <string.h>

#include "canvas.h"
#include "image_copy.h"
#include "line_layout.h"
#include "remote.h"
#include "strips.h"
#include "text_batch.h"
#include "utils/memory.h"

#define COMMANDS_MAX        (256)
#define DATA_SIZE           (16 * 1024)
#define BUFFERS_MAX         (3)
#define BUFFERS_4MB         (2)
#define DEFERRED_MAX        (32)     // All covers of a look can go in one frame
#define RAW_SIZE            (12 * 1024) // For one frame, and the most that was ever needed. What doesn't fit is drawn by libdragon, which takes longer
#ifndef BLOCKS_MAX                      // Tests make it smaller
#define BLOCKS_MAX          (64)        // For one frame
#endif
#define SENDINGS_MAX        (128)
#define LAST_FRAME_PIXELS_MIN   (16 * 1024)     // Less is drawn again just as fast
#define BATCH_CHARS_MAX     (1024)
#define BATCH_KEYS_MAX      (256)
#define PART_CHARS_MAX      (128)
#define COVERS_MAX          (24)        // Looked at for what they hide of the background
#define COVER_PIXELS_MIN    (1000)
#define SEGMENTS_MAX        (8)
#define SEGMENT_MIN         (3)         // Fewer commands are drawn directly
#define SEGMENTS_AGE        (30)        // Frames until they are given up
#define RETRY_FRAMES        (64)
#define KEPT_FIELDS         (1.95f)     // From the start of a new frame, over one that repeats it, to the next one
#define RETRY_RESERVE       (400 * 1024) // What the covers and the page of a game look for
#define BLOCK_RESERVE       (96 * 1024) // More than any single command needs in a block
#define RESERVES_MAX        (8)         // Looked for in one piece, as looking takes 10 us
#define BLOCK_PIECE         (33 * 1024) // The most that libdragon takes at once for a block
#define BLOCK_PIECES        (3)
#define PICTURE_DATA        (2 * 1024)  // Room for the largest command in a picture
#define TEXT_MARGIN         (3)         // Glyphs and their outlines can be a bit outside of the text area
#define IMAGE_SAMPLES       (47)        // A prime number, so that they are in different columns
#define ROUND_UP(n, d)      ((((n) + (d) - 1) / (d)) * (d))

typedef struct {
    canvas_draw_t *draw;
    const void *data;
    rdpq_paragraph_t *paragraph;        // To free after the frame
} command_t;

/** What a framebuffer or the background shows. */
typedef struct {
    const void *buffer;
    bool known;
    int count;
    drawn_t drawn[COMMANDS_MAX];
    rspq_block_t *blocks[BLOCKS_MAX];   // How it was drawn
    int block_count;
    void *raw;                          // Commands for the RDP that go with the blocks, NULL without memory for it
    int raw_used;
} content_t;

static surface_t *target = NULL;        // Only while noting down
static bool immediate = false;          // There were too many commands
static const void *last_shown = NULL;    // Up to canvas_check_frame()
static const void *previous = NULL;     // The buffer before, if all of it was drawn here
static const void *on_screen = NULL;    // The last one that canvas_show() showed
static surface_t *kept = NULL;          // Not shown, see canvas_try_get_display()
static bool may_keep = false;           // The last frame was new everywhere
static uint32_t got_at[2];              // When the last two frames began

static command_t commands[COMMANDS_MAX];
static drawn_t drawn[COMMANDS_MAX];
static int count = 0;
static uint8_t data[DATA_SIZE] __attribute__((aligned(8)));
static size_t data_used = 0;

static content_t first_contents[BUFFERS_4MB];
static content_t *contents[BUFFERS_MAX] = { &first_contents[0], &first_contents[1] };
static int content_count = BUFFERS_4MB; // With fewer than there are buffers, everything is drawn in every frame
static content_t *drawing = NULL;       // What is drawn in blocks
static bool recording = false;
static bool memory_is_short = false;    // The rest of the frame is drawn directly
static int reserves = 0;                // Known to be free, each is enough for one command

/** What the RSP gets when all of the frame is ready, except for send_early(). While the RDP draws, everything else takes much longer. */
static struct {
    rspq_block_t *block;
    void *raw;                          // To run after the block, or NULL
    int raw_size;
    area_t part;                        // Where it draws
} sendings[SENDINGS_MAX];
static int sending_count = 0;

/** Until another buffer is used, the RSP puts the next commands into the free end of a block, even after it was freed. */
static uint64_t nothing[2] __attribute__((aligned(16))) = { 0xC000000000000000, 0xC000000000000000 };

static int next_content = 0;

static content_t *background_content = NULL;     // Without it there is no background
static surface_t background;
static rspq_block_t *copy_modes[2];         // The second one leaves out pixels with alpha 0
#ifdef CANVAS_WITHOUT_BACKGROUND
static bool background_is_allowed = false;
#else
static bool background_is_allowed = true;
#endif
static bool background_is_lent = false;     // It comes back, so there is no new one until then
static int background_wait = 0;             // Frames until the next try
static bool lends_background = false;
static bool background_is_a_picture = false;
static int background_count = 0;        // Commands that are in the background
static bool background_is_fast = false; // As fast to draw as to copy

/** Commands that were the same in the last two frames, while something behind them changed everywhere. */
static struct {
    int first, last;
    rspq_block_t *block;
} segments[SEGMENTS_MAX];
static int segment_count = 0;
static drawn_t whole[COMMANDS_MAX];     // The last frame that was drawn as a whole
static int whole_count = 0;
static int frames_since_whole = 0;

static void (*before_show) (void) = NULL;

static area_t clip;
static bool has_clip = false;

/** Set while something is drawn into a picture. The rest is what to go back to. */
static struct {
    surface_t *surface;
    bool had_clip;
    int count;
    size_t data_used;
} picture;

static struct {
    void (*function) (void *);
    void *arg;
} deferred[DEFERRED_MAX];
static int deferred_count = 0;

#ifdef FEATURE_PERF_TRACE
bool canvas_draws_everything = false;
#else
#define canvas_draws_everything (false)
#endif

static area_t screen (void) {
    if (picture.surface) {
        return (area_t) { 0, 0, picture.surface->width, picture.surface->height };
    }
    return (area_t) { 0, 0, display_get_width(), display_get_height() };
}

/** Without may_alias the compiler can leave out what was just stored in the struct. */
typedef uint32_t __attribute__((may_alias)) word_t;

static uint32_t hash_words (uint32_t hash, const void *bytes, size_t size) {
    const word_t *words = bytes;
    for (size_t i = 0; i < size / 4; i++) {
        hash = (hash ^ words[i]) * 0x9E3779B1;
        hash ^= hash >> 15;
    }
    return hash;
}

typedef struct {
    area_t clip;
    int16_t x, y, width;
    uint8_t style, note_style, align;
    int16_t note;               // Where it starts in the text, 0 for none
    char text[];
} line_t;

static area_t lines_clip;       // Of the lines in text_batch.h, which are in the default font
static area_t lines_visible;
static bool lines_need_libdragon;

static void end_recording (void) {
    if (recording) {
        recording = false;
        assertf(sending_count < SENDINGS_MAX, "Too much to send");
        rspq_block_t *block = rspq_block_end();
        drawing->blocks[drawing->block_count++] = block;
        sendings[sending_count].block = block;
        sendings[sending_count++].raw = NULL;
    }
}

/** Characters of lines that were noted down one after the other. They are drawn together. */
static struct {
    area_t clip;
    area_t visible;
    int count;
    rdpq_paragraph_char_t chars[BATCH_CHARS_MAX];
    int key_count;
    struct {
        uint32_t key;
        int count;
        int glyph;              // Any of them
    } keys[BATCH_KEYS_MAX];
} batch;

/** Index of the texture and style of a character. Most characters have the same as the last one. */
static int find_key (uint32_t sort_key, int last) {
    uint32_t key = sort_key >> 8;       // The rest is a part of the position
    if (last < batch.key_count && batch.keys[last].key == key) {
        return last;
    }
    for (int i = 0; i < batch.key_count; i++) {
        if (batch.keys[i].key == key) {
            return i;
        }
    }
    batch.keys[batch.key_count].key = key;
    batch.keys[batch.key_count].count = 0;
    return batch.key_count++;
}

/**
 * Text is never drawn in fill or copy mode: libdragon would write the clip area into the block of the font, and all later
 * runs of that block would use it again. Fonts without an outline lose letters then.
 */
static void render (const rdpq_paragraph_t *text, float x, float y) {
    rdpq_set_mode_standard();
    rdpq_paragraph_render(text, x, y);
}

static void send (void) {
    end_recording();
    if (rdpq_get_attached() == NULL) {
        rdpq_attach(target, NULL);
    }
    for (int i = 0; i < sending_count; i++) {
        bool is_copy = sendings[i].block == copy_modes[0] || sendings[i].block == copy_modes[1];
        if (sendings[i].raw) {
            const area_t *part = &sendings[i].part;
            rdpq_sync_pipe();               // libdragon doesn't see the raw copies before it
            // Copies begin at the part already, see canvas_set_copy_mode()
            rdpq_set_scissor(is_copy ? 0 : part->x0, part->y0, part->x1, part->y1);
        }
        if (sendings[i].raw && !is_copy) {
            rdpq_set_mode_standard();       // See render()
        }
        rspq_block_run(sendings[i].block);
        if (sendings[i].raw) {
            rdpq_exec(sendings[i].raw, sendings[i].raw_size);
        }
    }
    sending_count = 0;
    // libdragon doesn't know what the raw commands used.
    rdpq_sync_pipe();
    rdpq_sync_tile();
    rdpq_sync_load();
}

/** Large and quickly recorded, so the RDP can draw it while the rest is recorded. */
static void send_early (void) {
    send();
    rspq_flush();
}

/** For one more command in a block. The memory is often in smaller pieces, but looking for one large piece is faster. */
static bool has_block_memory (void) {
    if (memory_is_free(BLOCK_RESERVE)) {
        return true;
    }
    void *volatile pieces[BLOCK_PIECES];     // See memory_is_free()
    bool has_all = true;
    for (int i = 0; i < BLOCK_PIECES; i++) {
        pieces[i] = malloc(BLOCK_PIECE);
        has_all = has_all && pieces[i];
    }
    for (int i = 0; i < BLOCK_PIECES; i++) {
        free(pieces[i]);
    }
    return has_all;
}

#ifdef FEATURE_PERF_TRACE
static uint32_t frames_drawn = 0, frames_direct = 0;

static void log_direct (void) {
    if (++frames_direct == 1 || frames_direct % 20 == 0) {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("CANVAS draws directly, time %lu: %s, %d blocks, %d KB free\n", frames_direct,
            !recording && drawing->block_count == BLOCKS_MAX ? "too many blocks" : "no memory for a block", drawing->block_count, (heap.total - heap.used) / 1024);
    }
}

/** With 8 MB a test fails when it is too many, see check_log.py. A test that asks for it with BLOCKS_MAX doesn't. */
void canvas_log_frames (void) {
    if (BLOCKS_MAX > 1) {
        debugf("CANVAS with %d MB: %lu frames, %lu direct\n", get_memory_size() >> 20, frames_drawn, frames_direct);
    }
}
#endif

/**
 * libdragon stops the console when a block runs out of memory, and drawing can't be taken back halfway.
 * So look before every command, and send what there is when memory gets short. The rest is then drawn directly.
 */
static void check_recording (void) {
    if (!drawing || memory_is_short) {
        return;
    }
    if (reserves == 0) {
        reserves = memory_is_free(RESERVES_MAX * BLOCK_RESERVE) ? RESERVES_MAX : has_block_memory() ? 1 : 0;
    }
    if (reserves-- == 0 || (!recording && drawing->block_count == BLOCKS_MAX)) {
        memory_is_short = true;
#ifdef FEATURE_PERF_TRACE
        log_direct();
#endif
        send();
    } else if (!recording) {
        if (sending_count >= SENDINGS_MAX - 1) {
            send();
        }
        rspq_block_begin();
        recording = true;
    }
}

/** Room for commands that run after everything until now, NULL if libdragon has to draw. */
static void *add_raw (int size) {
    if (!drawing || !drawing->raw || drawing->raw_used + size > RAW_SIZE) {
        return NULL;
    }
    end_recording();
    return drawing->raw + drawing->raw_used;
}

static void add_sending (rspq_block_t *block, void *raw, int size, const area_t *part) {
    if (sending_count >= SENDINGS_MAX - 1) {      // end_recording() needs one
        send();
    }
    sendings[sending_count].block = block;
    sendings[sending_count].raw = raw;
    sendings[sending_count].raw_size = size;
    sendings[sending_count++].part = *part;
    drawing->raw_used += size;
}

/** Returns false if libdragon has to draw the batch. */
static bool put_batch (void) {
    void *raw = lines_need_libdragon ? NULL : add_raw(text_batch_count() * sizeof(text_command_t));
    if (!raw) {
        return false;
    }
    text_run_t runs[TEXT_RUNS_MAX];
    int count = text_batch_put(raw, runs);
    for (int i = 0; i < count; i++) {
        add_sending(runs[i].setup, runs[i].commands, runs[i].size, &lines_visible);
    }
    if (memory_is_short) {
        send();
    }
    return count > 0;
}

/** Returns false if libdragon has to draw the characters. */
static bool put_paragraphs (const int *order) {
    text_command_t *raw = add_raw(batch.count * sizeof(text_command_t));
    if (!raw) {
        return false;
    }
    rspq_block_t *setups[batch.key_count];
    text_command_t *next[batch.key_count];
    const font_glyph_t *glyphs[batch.key_count];
    text_command_t *end = raw;
    for (int i = 0; i < batch.key_count; i++) {
        int k = order[i];
        uint32_t key = batch.keys[k].key;
        setups[k] = text_commands_get_setup(key >> 16, (key >> 8) & 0xFF, key & 0xFF, batch.keys[k].glyph);
        if (!setups[k]) {
            return false;
        }
        glyphs[k] = fonts_get_glyphs(key >> 16);
        next[k] = end;
        end += batch.keys[k].count;
    }
    for (int i = 0, key = 0; i < batch.count; i++) {
        const rdpq_paragraph_char_t *c = &batch.chars[i];
        key = find_key(c->sort_key, key);
        text_commands_put(next[key]++, &glyphs[key][c->glyph], c->x, c->y);
    }
    data_cache_hit_writeback(raw, batch.count * sizeof(text_command_t));
    for (int i = 0; i < batch.key_count; i++) {
        int k = order[i];
        add_sending(setups[k], next[k] - batch.keys[k].count, batch.keys[k].count * sizeof(text_command_t), &batch.visible);
    }
    if (memory_is_short) {
        send();
    }
    return true;
}

/** Characters with the same texture go together. Loading one takes as long as drawing a few characters. */
static void draw_paragraphs (void) {
    if (batch.count == 0) {
        return;
    }
    // Outlines overlap, so the order has to be the same with any other lines in the batch.
    int order[BATCH_KEYS_MAX];
    for (int i = 0; i < batch.key_count; i++) {
        int j = i;
        for (; j > 0 && batch.keys[order[j - 1]].key > batch.keys[i].key; j--) {
            order[j] = order[j - 1];
        }
        order[j] = i;
    }
    if (put_paragraphs(order)) {
        batch.count = batch.key_count = 0;
        return;
    }
    check_recording();
    rdpq_set_scissor(batch.visible.x0, batch.visible.y0, batch.visible.x1, batch.visible.y1);
    // In parts on the stack, because there may be no memory for all of it
    uint8_t memory[sizeof(rdpq_paragraph_t) + ((PART_CHARS_MAX + 1) * sizeof(rdpq_paragraph_char_t))] __attribute__((aligned(8))) = { 0 };
    rdpq_paragraph_t *part = (rdpq_paragraph_t *)memory;
    for (int i = 0, left = batch.count; i < batch.key_count; i++) {
        for (int j = 0; j < batch.count; j++) {
            if (batch.chars[j].sort_key >> 8 != batch.keys[order[i]].key) {
                continue;
            }
            part->chars[part->nchars++] = batch.chars[j];
            if (--left == 0 || part->nchars == PART_CHARS_MAX) {
                part->chars[part->nchars] = (rdpq_paragraph_char_t) { 0 };
                render(part, 0, 0);
                part->nchars = 0;
            }
        }
    }
    batch.count = 0;
    batch.key_count = 0;
}

static void draw_batch (void) {
    if (text_batch_count() > 0 && !put_batch()) {
        check_recording();
        rdpq_set_scissor(lines_visible.x0, lines_visible.y0, lines_visible.x1, lines_visible.y1);
        rdpq_set_mode_standard();       // See render()
        text_batch_draw();
    }
    draw_paragraphs();
}

/** Draw it later, with the lines before and after it. */
static void batch_text (const rdpq_paragraph_t *line, int x, int y, const area_t *clip, const area_t *part) {
    int count = line->nchars < BATCH_KEYS_MAX ? line->nchars : BATCH_KEYS_MAX;
    if (memcmp(&batch.clip, clip, sizeof(area_t)) != 0 || batch.count + count > BATCH_CHARS_MAX || batch.key_count + count > BATCH_KEYS_MAX) {
        draw_batch();
    }
    if (text_batch_count() > 0) {
        draw_batch();
    }
    if (batch.count == 0) {
        batch.clip = *clip;
        batch.visible = *part;
    }
    batch.visible = area_join(&batch.visible, part);
    x += lroundf(line->x0);
    y += lroundf(line->y0);
    for (int i = 0, key = 0; i < count; i++) {
        rdpq_paragraph_char_t c = line->chars[i];
        c.x += x;
        c.y += y;
        key = find_key(c.sort_key, key);
        batch.keys[key].count++;
        batch.keys[key].glyph = c.glyph;
        batch.chars[batch.count++] = c;
    }
}

static void draw_line (const void *arg, const area_t *part) {
    const line_t *it = arg;
    const char *note = it->note ? it->text + it->note : NULL;
    bool is_plain = fonts_get_body() == FNT_DEFAULT && it->note_style == STL_GRAY;
    const line_layout_t *line = is_plain ? line_layout_get(it->align, it->width, it->text, note) : NULL;
    if (!line) {
        rdpq_paragraph_t *paragraph = line_layout_build(it->style, it->note_style, it->align, it->width, it->text, note);
        batch_text(paragraph, it->x, it->y, &it->clip, part);
        rdpq_paragraph_free(paragraph);
        return;
    }

    if (line->count == 0) {
        return;
    }
    draw_paragraphs();
    if (text_batch_count() > 0 && (lines_need_libdragon != line->needs_libdragon || memcmp(&lines_clip, &it->clip, sizeof(area_t)) != 0)) {
        draw_batch();
    }
    if (!text_batch_add(line, it->x, it->y, it->style)) {
        draw_batch();
        text_batch_add(line, it->x, it->y, it->style);
    }
    if (text_batch_count() == line->count) {
        lines_clip = it->clip;
        lines_need_libdragon = line->needs_libdragon;
        lines_visible = *part;
    }
    lines_visible = area_join(&lines_visible, part);
}

typedef struct {
    area_t clip;
    const rdpq_paragraph_t *paragraph;
    int16_t x, y;
} label_t;

static void draw_label (const void *arg, const area_t *part) {
    const label_t *it = arg;
    batch_text(it->paragraph, it->x, it->y, &it->clip, part);
}

typedef struct {
    surface_t image;
    float x, y;
    bool scaled;
    rdpq_blitparms_t parms;
} image_t;

static bool put_copy (const surface_t *image, int x, int y, const area_t *part, bool see_through);
static void draw_see_through (const void *arg, const area_t *part);

static void run (const command_t *command, const area_t *area, const area_t *part) {
    area_t visible = *area;
    if (area_intersect(&visible, part)) {
        if (command->draw == draw_line) {
            draw_line(command->data, &visible);
            return;
        }
        if (command->draw == draw_label) {
            draw_label(command->data, &visible);
            return;
        }
        draw_batch();
        if (command->draw == draw_see_through) {
            const image_t *it = command->data;      // A list has 20 of them
            if (put_copy(&it->image, it->x, it->y, &visible, true)) {
                return;
            }
        }
        check_recording();
        rdpq_set_scissor(visible.x0, visible.y0, visible.x1, visible.y1);
        command->draw(command->data, &visible);
    }
}

static void reset_scissor (void) {
    rdpq_set_scissor(0, 0, display_get_width(), display_get_height());
}

void canvas_set_copy_mode (const area_t *part, bool see_through) {
    rdpq_set_scissor(0, part->y0, part->x1, part->y1);
    rdpq_set_mode_copy(see_through);
}

static void copy_image (const surface_t *image, int x, int y, const area_t *part) {
    canvas_set_copy_mode(part, false);
    if (strips_can_draw(image)) {
        strips_copy(image, part, part->x0 - x, part->y0 - y);
        return;
    }
    rdpq_tex_blit(image, part->x0, part->y0, &(rdpq_blitparms_t) {
        .s0 = part->x0 - x,
        .t0 = part->y0 - y,
        .width = part->x1 - part->x0,
        .height = part->y1 - part->y0,
    });
    rdpq_sync_pipe();       // See canvas_set_copy_mode()
}

/** Returns false if libdragon has to copy it. */
static bool put_copy (const surface_t *image, int x, int y, const area_t *part, bool see_through) {
    int size = image_copy_get_size(part);
    void *raw = add_raw(size);
    if (!raw) {
        return false;
    }
    rspq_block_t **mode = &copy_modes[see_through];
    if (!*mode) {
        rspq_block_begin();
        rdpq_set_mode_copy(see_through);
        *mode = rspq_block_end();
    }
    image_copy_put(raw, image, x, y, part);
    add_sending(*mode, raw, size, part);
    if (memory_is_short) {
        send();
    }
    return true;
}

/** Copy a part of an image as large as the screen. */
static void copy_part (const surface_t *image, const area_t *part) {
    if (!put_copy(image, 0, 0, part, false)) {
        check_recording();
        copy_image(image, 0, 0, part);
    }
}

void canvas_leave_block (void) {
    data_cache_hit_writeback(nothing, sizeof(nothing));
    rdpq_exec(nothing, sizeof(nothing));
}

/** Without a known content everything is damaged. */
static void find_damage (damage_t *damage, const content_t *content, int new_count) {
    damage->count = 0;
    if (canvas_draws_everything || !content->known) {
        damage_add(damage, screen());
    } else {
        damage_find(damage, content->drawn, content->count, drawn, new_count);
    }
}

static void remember (content_t *content, int new_count) {
    content->known = true;
    content->count = new_count;
    memcpy(content->drawn, drawn, new_count * sizeof(drawn_t));
}

static void draw_fill (const void *arg, const area_t *part);
static void draw_image (const void *arg, const area_t *part);

/** The fill that is all one sees of the background in this area, or -1. It is much faster than copying the background. */
static int find_plain_fill (const area_t *part, int background_count) {
    for (int i = background_count - 1; i >= 0; i--) {
        const area_t *area = &drawn[i].area;
        area_t common = *area;
        if (!area_intersect(&common, part)) {
            continue;
        }
        bool covers = memcmp(&common, part, sizeof(common)) == 0;
        return covers && commands[i].draw == draw_fill ? i : -1;
    }
    return -1;
}

static bool is_opaque (const command_t *command) {
    return command->draw == draw_fill || (command->draw == draw_image && !((const image_t *)command->data)->scaled);
}

/** The background, except for what gets covered anyway, like behind the rows of a list. */
static void draw_background (const area_t *part, int background_count, int last) {
    area_t covers[COVERS_MAX];
    int cover_count = 0;
    for (int i = background_count; i < last && cover_count < COVERS_MAX; i++) {
        area_t area = drawn[i].area;
        if (is_opaque(&commands[i]) && area_intersect(&area, part) && (area.x1 - area.x0) * (area.y1 - area.y0) >= COVER_PIXELS_MIN) {
            covers[cover_count++] = area;
        }
    }
    area_t areas[DAMAGE_AREAS_MAX];
    int area_count = damage_uncovered(*part, covers, cover_count, areas);
    for (int i = 0; i < area_count; i++) {
        const area_t *area = &areas[i];
        int plain = find_plain_fill(area, background_count);
        if (plain >= 0) {
            run(&commands[plain], area, area);
        } else {
            draw_batch();
            copy_part(&background, area);
        }
    }
}

static void draw_damage (const damage_t *damage, int first, int last) {
    for (int i = 0; i < damage->count; i++) {
        const area_t *part = &damage->areas[i];
        if (first > 0) {
            draw_background(part, first, last);
        }
        for (int j = first; j < last; j++) {
            run(&commands[j], &drawn[j].area, part);
        }
        draw_batch();
    }
}

/** What a frame was drawn with. The RDP must be done with it. */
static void free_blocks (content_t *content) {
    while (content->block_count > 0) {
        rspq_block_free(content->blocks[--content->block_count]);
    }
}

static void free_segments (void) {
    for (int i = 0; i < segment_count; i++) {
        // It can still be in use for the last frame.
        rdpq_call_deferred((void (*)(void *))rspq_block_free, segments[i].block);
    }
    segment_count = 0;
    whole_count = 0;
}

static bool is_kept (int first, int last) {
    return memcmp(&whole[first], &drawn[first], (last - first) * sizeof(drawn_t)) == 0;
}

static void add_segment (int place, int first, int last) {
    if (last - first < SEGMENT_MIN || segment_count == SEGMENTS_MAX || !has_block_memory()) {
        return;
    }
    area_t all = screen();
    rspq_block_begin();
    int next = first;
    do {
        run(&commands[next], &drawn[next].area, &all);
    } while (++next < last && has_block_memory());
    draw_batch();
    memmove(&segments[place + 1], &segments[place], (segment_count - place) * sizeof(segments[0]));
    segments[place].first = first;
    segments[place].last = next;
    segments[place].block = rspq_block_end();
    segment_count++;
}

/** Keeps the segments that are still right, and records what else stopped changing. */
static void find_segments (void) {
    int good = 0;
    for (int i = 0; i < segment_count; i++) {
        if (segments[i].last <= count && is_kept(segments[i].first, segments[i].last)) {
            segments[good++] = segments[i];
        } else {
            rdpq_call_deferred((void (*)(void *))rspq_block_free, segments[i].block);
        }
    }
    segment_count = good;
    int next = 0;
    for (int i = 0, first = 0; i <= count; i++) {
        bool is_segment = next < segment_count && segments[next].first == i;
        bool goes_on = !is_segment && i < count && i < whole_count && is_kept(i, i + 1);
        // Never the background and what is on it in one, because they change at other times
        if (!goes_on || i == background_count) {
            int before = segment_count;
            add_segment(next, first, i);
            next += segment_count - before;
            first = goes_on ? i : i + 1;
        }
        if (is_segment) {
            i = segments[next++].last - 1;
            first = i + 1;
        }
    }
    memcpy(whole, drawn, count * sizeof(drawn_t));
    whole_count = count;
    frames_since_whole = 0;
}

static void draw_whole (void) {
    area_t all = screen();
    int segment = 0;
    for (int i = 0; i < count; i++) {
        if (i == background_count) {
            draw_batch();
            send_early();
        }
        if (segment < segment_count && segments[segment].first == i) {
            draw_batch();
            end_recording();
            add_sending(segments[segment].block, nothing, sizeof(nothing), &all);
            if (memory_is_short) {
                send();
            }
            i = segments[segment++].last - 1;
        } else {
            run(&commands[i], &drawn[i].area, &all);
        }
    }
    draw_batch();
}

/** The memory was full before. Something may be gone since, but the rest of the menu needs some too. */
static bool try_background_again (void) {
    if (--background_wait > 0) {
        return false;
    }
    background_wait = RETRY_FRAMES;
    return memory_is_free((display_get_width() * display_get_height() * 2) + RETRY_RESERVE);
}

static bool allocate_background (void) {
    if (!background.buffer && background_is_allowed && !background_is_lent && background_content) {
        if (background_wait > 0 && !try_background_again()) {
            return false;
        }
        background = surface_alloc(FMT_RGBA16, display_get_width(), display_get_height());
        if (background.buffer) {
            background_wait = 0;
            background_is_a_picture = false;
        } else {
            background_wait = RETRY_FRAMES;
        }
    }
    return background.buffer != NULL;
}

static content_t *find_content (const void *buffer) {
    for (int i = 0; i < content_count; i++) {
        if (contents[i]->buffer == buffer) {
            return contents[i];
        }
    }
    return NULL;
}

static int count_pixels (const damage_t *damage) {
    int pixels = 0;
    for (int i = 0; i < damage->count; i++) {
        const area_t *area = &damage->areas[i];
        pixels += (area->x1 - area->x0) * (area->y1 - area->y0);
    }
    return pixels;
}

/**
 * After a change of the page each buffer needs all of it. The one shown last has it already, so it can be copied from
 * there, if not much is in `recent`: what changed since then.
 */
static bool find_last_frame (const damage_t *damage, damage_t *recent) {
    const content_t *last = previous && previous != target->buffer ? find_content(previous) : NULL;
    int pixels = count_pixels(damage);
    if (!last || !last->known || pixels < LAST_FRAME_PIXELS_MIN || canvas_draws_everything) {
        return false;
    }
    find_damage(recent, last, count);
    return count_pixels(recent) <= pixels / 2;
}

/**
 * After a frame that is new everywhere, one without any change would only copy it to the next buffer. The RDP takes 10 ms or more for that.
 * Only one: with nothing to do the other buffers get their copy, or it would have to come when something moves again.
 */
static bool is_repeated (void) {
    const content_t *last = may_keep && previous && previous == on_screen && previous != target->buffer ? find_content(previous) : NULL;
    if (!last || !last->known || content_count < BUFFERS_MAX || canvas_draws_everything) {
        return false;
    }
    damage_t damage;
    find_damage(&damage, last, count);
    return damage.count == 0;
}

/** All of the damage except for the recent one. */
static void copy_last_frame (const damage_t *damage, const damage_t *recent) {
    surface_t image = surface_make(CachedAddr(previous), surface_get_format(target), target->width, target->height, target->stride);
    for (int i = 0; i < damage->count; i++) {
        area_t areas[DAMAGE_AREAS_MAX];
        int area_count = damage_uncovered(damage->areas[i], recent->areas, recent->count, areas);
        for (int j = 0; j < area_count; j++) {
            copy_part(&image, &areas[j]);
        }
    }
}

static bool update_background (void) {
    if (background_count == 0 || canvas_draws_everything) {
        return false;
    }
    if (!allocate_background()) {
        return false;
    }
    damage_t damage;
    find_damage(&damage, background_content, background_count);
    if (damage.count > 0) {
        rdpq_attach(&background, NULL);
        draw_damage(&damage, 0, background_count);
        rdpq_detach();
        remember(background_content, background_count);
    }
    return true;
}

#ifdef CANVAS_CHECK
/** Draw the whole frame somewhere else and compare. */
static void check (void) {
    // Taken from the start, or a look uses the memory before the first check.
    static uint16_t pixels[640 * 480] __attribute__((aligned(64)));
    surface_t expected = surface_make_linear(UncachedAddr(pixels), FMT_RGBA16, target->width, target->height);
    assertf(target->width * target->height <= 640 * 480, "Too large for the check");
    area_t all = screen();
    rdpq_attach(&expected, NULL);
    for (int i = 0; i < count; i++) {
        run(&commands[i], &drawn[i].area, &all);
    }
    draw_batch();
    reset_scissor();
    rdpq_detach_wait();
    size_t size = target->stride * target->height;
    const uint16_t *a = CachedAddr(target->buffer), *b = CachedAddr(expected.buffer);
    data_cache_hit_invalidate((void *)a, size);
    data_cache_hit_invalidate((void *)b, size);
    int wrong = 0;
    for (int i = 0; i < target->width * target->height; i++) {
        if (a[i] != b[i] && wrong++ == 0) {
            debugf("CANVAS wrong at %d,%d: %04x, not %04x, %d commands\n", i % target->width, i / target->width, a[i], b[i], count);
        }
    }
    static int frames = 0;
    if (wrong || ++frames % 100 == 0) {
        debugf("CANVAS frame %d: %d wrong\n", frames, wrong);
    }
}
#endif

static void forget_buffer (const void *buffer) {
    content_t *content = find_content(buffer);
    if (content) {
        content->known = false;
    }
}

static void reset (void) {
    for (int i = 0; i < count; i++) {
        if (commands[i].paragraph) {
            rdpq_paragraph_free(commands[i].paragraph);
        }
    }
    count = 0;
    data_used = 0;
    background_count = 0;
}

void canvas_init (void) {
    if (!is_memory_expanded()) {
        return;
    }
    background_content = calloc(1, sizeof(content_t));
    contents[content_count] = calloc(1, sizeof(content_t));
    content_count += contents[content_count] != NULL;
}

static surface_t *take_kept (void) {
    surface_t *display = kept;
    kept = NULL;
    return display;
}

static void note_start (void) {
    got_at[1] = got_at[0];
    got_at[0] = TICKS_READ();
}

surface_t *canvas_try_get_display (void) {
    // Unsigned: after 46 seconds without a picture the difference is negative.
    if (kept && (uint32_t)TICKS_SINCE(got_at[1]) < (uint32_t)(KEPT_FIELDS * TICKS_PER_SECOND / display_get_refresh_rate())) {
        return NULL;
    }
    surface_t *display = kept ? take_kept() : display_try_get();
    if (display) {
        note_start();
    }
    return display;
}

surface_t *canvas_get_display (void) {
    surface_t *display = kept ? take_kept() : display_get();
    note_start();
    return display;
}

/** Shows nothing new, so the one on the screen can stay. */
static void keep_display (void) {
    may_keep = false;
    kept = target;
    last_shown = NULL;
}

void canvas_begin (surface_t *display) {
    assertf(!target, "canvas_begin twice");
    rspq_highpri_sync();    // Without a wait it runs the deferred calls that are due. They were left until enough was drawn.
    target = display;
    immediate = false;
    has_clip = false;
}

void canvas_before_show (void (*function) (void)) {
    before_show = function;
}

void canvas_show (void) {
    if (before_show) {
        void (*function) (void) = before_show;
        before_show = NULL;
        function();
    }
    fonts_set_page_styles(NULL);
    remote_end_step("build");
    if (immediate) {
        reset_scissor();
        rdpq_detach_show();
        forget_buffer(target->buffer);
        last_shown = on_screen = target->buffer;
    } else if (is_repeated()) {
        keep_display();
    } else {
        content_t *content = find_content(target->buffer);
        if (!content) {
            // The display was opened again. The block can still be in use for the buffer that had this place.
            rspq_wait();
            content = contents[next_content];
            next_content = (next_content + 1) % content_count;
            content->buffer = target->buffer;
            content->known = false;
        }
        damage_t damage;
        find_damage(&damage, content, count);
        // While the color behind everything changes, a background would only be drawn to be copied once.
        area_t all = screen();
        if (background_count > 0) {
            allocate_background();      // Before the pictures of a look take the memory
        }
        damage_t recent;
        bool has_last_frame = find_last_frame(&damage, &recent);
        bool is_whole = !has_last_frame && background_is_fast && background_count > 0 && damage.count == 1 && memcmp(&damage.areas[0], &all, sizeof(all)) == 0;
        // A fast background is drawn again where the last frame differs. It has changed, or there would be no need for that frame.
        bool has_background = !is_whole && !(has_last_frame && background_is_fast) && update_background();
        // The queue is short, and filling it directly means waiting for the RDP. The old blocks aren't used any more, like the buffer.
        // rspq_block_begin_reuse() writes past the end of its memory when fonts load their textures.
        free_blocks(content);
        text_commands_start_frame();
        if (is_whole) {
            find_segments();
        } else if (++frames_since_whole == SEGMENTS_AGE) {
            free_segments();
        }
        if (!content->raw && memory_is_free(RAW_SIZE + BLOCK_RESERVE)) {
            content->raw = memalign(16, RAW_SIZE);
        }
        content->raw_used = 0;
        drawing = content;
#ifdef FEATURE_PERF_TRACE
        frames_drawn++;
#endif
        memory_is_short = false;
        reserves = 0;
        data_cache_hit_writeback(nothing, sizeof(nothing));
        if (is_whole) {
            draw_whole();
        } else {
            if (has_last_frame) {
                copy_last_frame(&damage, &recent);
                send_early();
                damage = recent;
            }
            draw_damage(&damage, has_background ? background_count : 0, count);
        }
        send();
        drawing = NULL;
        canvas_leave_block();
        reset_scissor();
        remote_end_step("draw");
#ifdef CANVAS_CHECK
        check();
#endif
        rdpq_detach_show();
        remember(content, count);
        last_shown = on_screen = target->buffer;
        may_keep = is_whole;
    }
    target = NULL;
    has_clip = false;
    reset();
    for (int i = 0; i < deferred_count; i++) {
        rdpq_call_deferred(deferred[i].function, deferred[i].arg);
    }
    deferred_count = 0;
}

void canvas_end_background (bool is_fast) {
    if (target && !immediate) {
        background_count = count;
        background_is_fast = is_fast;
    }
}

void canvas_forget (void) {
    for (int i = 0; i < content_count; i++) {
        contents[i]->known = false;
    }
    if (background_content) {
        background_content->known = false;
    }
    free_segments();
}

bool canvas_has_background (void) {
    return background.buffer != NULL;
}

surface_t canvas_borrow_background (void) {
    free_segments();
    rspq_wait();
    surface_t lent = background;
    background = (surface_t) { 0 };
    background_is_lent = true;
    canvas_forget();
    return lent;
}

void canvas_return_background (surface_t lent) {
    rspq_wait();
    surface_free(&background);
    background = lent;
    background_is_lent = false;
    if (!background_is_allowed) {
        surface_free(&background);      // Somebody else made room in the meantime
    }
    background_wait = 0;
    canvas_forget();
}

void canvas_lend_to_pictures (bool lend) {
    lends_background = lend;
}

static bool fits_screen (uint32_t width, uint32_t height) {
    return width == display_get_width() && height == display_get_height();
}

surface_t canvas_alloc_picture (uint32_t width, uint32_t height) {
    surface_t picture = surface_alloc(FMT_RGBA16, width, height);
    if (!picture.buffer && lends_background && canvas_has_background() && fits_screen(width, height)) {
        picture = canvas_borrow_background();
        background_is_a_picture = true;
    }
    return picture;
}

void canvas_free_picture (surface_t *picture) {
    // Without memory, surface_alloc() returns a surface that has a size but no buffer.
    if (background_is_a_picture && !canvas_has_background() && surface_has_owned_buffer(picture)
        && surface_get_format(picture) == FMT_RGBA16 && fits_screen(picture->width, picture->height)) {
        background_is_a_picture = false;
        canvas_return_background(*picture);
        *picture = (surface_t) { 0 };
        return;
    }
    surface_free(picture);
}

void canvas_keep_background (bool keep) {
    if (!keep) {
        free_segments();
        rspq_wait();
        surface_free(&background);
        for (int i = 0; i < content_count; i++) {
            free_blocks(contents[i]);       // Small ones, in the middle of the free memory
        }
    }
    background_is_allowed = keep;
    background_wait = 0;
#ifdef CANVAS_WITHOUT_BACKGROUND
    background_is_allowed = false;
#endif
    allocate_background();      // Now, before something small takes a part of the memory
    canvas_forget();
}

void canvas_check_frame (const surface_t *display) {
    if (display == kept) {
        return;     // What was shown before still is
    }
    if (last_shown != display->buffer) {
        forget_buffer(display->buffer);
    }
    previous = last_shown == display->buffer ? last_shown : NULL;
    last_shown = NULL;
}

void canvas_call_deferred (void (*function) (void *), void *arg) {
    if (!target) {
        rdpq_call_deferred(function, arg);
        return;
    }
    assertf(deferred_count < DEFERRED_MAX, "Too many deferred calls");
    deferred[deferred_count].function = function;
    deferred[deferred_count++].arg = arg;
}

void canvas_set_clip (int x0, int y0, int x1, int y1) {
    clip = (area_t) { x0, y0, x1, y1 };
    has_clip = true;
}

void canvas_reset_clip (void) {
    has_clip = false;
}

/** Draw what was noted down, and then everything else at once. */
static void stop_noting (void) {
    area_t all = screen();
    rdpq_attach(target, NULL);
    for (int i = 0; i < count; i++) {
        run(&commands[i], &drawn[i].area, &all);
    }
    draw_batch();
    reset();
    immediate = true;
}

/** Room for a command, NULL if nothing of it is visible. */
static void *add (canvas_draw_t *draw, area_t *area, size_t size) {
    area_t all = screen();
    if (!area_intersect(area, &all) || (has_clip && !area_intersect(area, &clip))) {
        return NULL;
    }
    size = ROUND_UP(size, 8);
    assertf(size <= DATA_SIZE, "Too much to draw at once");
    if (target && !immediate && !picture.surface && (count == COMMANDS_MAX || data_used + size > DATA_SIZE)) {
        stop_noting();
    }
    if (picture.surface) {
        data_used = picture.data_used;
    } else if (!target || immediate) {
        data_used = 0;
        count = 0;
    }
    void *room = data + data_used;
    memset(room + size - 8, 0, 8);
    commands[count] = (command_t) { .draw = draw, .data = room };
    drawn[count] = (drawn_t) { .hash = size, .area = *area };
    data_used += size;
    return room;
}

static void finish (uint32_t hash) {
    command_t *command = &commands[count];
    if (picture.surface) {
        run(command, &drawn[count].area, &drawn[count].area);
        if (command->paragraph) {
            rdpq_paragraph_free(command->paragraph);
        }
        return;
    }
    if (target && !immediate) {
        drawn[count].hash = hash_words(hash ^ (uint32_t)command->draw, command->data, data + data_used - (uint8_t *)command->data);
        count++;
        return;
    }
    if (!target && rdpq_get_attached()) {
        forget_buffer(rdpq_get_attached()->buffer);
    }
    rdpq_mode_push();
        run(command, &drawn[count].area, &drawn[count].area);
        draw_batch();
    rdpq_mode_pop();
    reset_scissor();
    count = 1;
    reset();
}

void canvas_custom (area_t area, canvas_draw_t *draw, const void *bytes, size_t size) {
    void *room = add(draw, &area, size);
    if (room) {
        memcpy(room, bytes, size);
        finish(0);
    }
}

static void draw_fill (const void *arg, const area_t *part) {
    rdpq_set_mode_fill(*(const color_t *)arg);
    rdpq_fill_rectangle(part->x0, part->y0, part->x1, part->y1);
}

void canvas_fill (int x0, int y0, int x1, int y1, color_t color) {
    canvas_custom((area_t) { x0, y0, x1, y1 }, draw_fill, &color, sizeof(color));
}

static void draw_blend (const void *arg, const area_t *part) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(*(const color_t *)arg);
    rdpq_fill_rectangle(part->x0, part->y0, part->x1, part->y1);
}

void canvas_blend (int x0, int y0, int x1, int y1, color_t color) {
    canvas_custom((area_t) { x0, y0, x1, y1 }, draw_blend, &color, sizeof(color));
}

static void draw_image (const void *arg, const area_t *part) {
    const image_t *it = arg;
    if (!it->scaled) {
        copy_image(&it->image, it->x, it->y, part);
        return;
    }
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_tex_blit(&it->image, it->x, it->y, &it->parms);
}

/** Another image can get the memory of one that was freed, so some of the pixels count too. */
static uint32_t hash_pixels (const surface_t *image) {
    uint32_t size = image->height * image->stride;
    uint32_t hash = size;
    for (uint32_t i = 1; i <= IMAGE_SAMPLES; i++) {
        uint32_t offset = (((uint64_t)size * i) / IMAGE_SAMPLES) - 4;
        hash = hash_words(hash, UncachedAddr(image->buffer) + (offset & ~3), 4);
    }
    return hash;
}

void canvas_image (const surface_t *image, float x, float y, const rdpq_blitparms_t *parms) {
    float width = image->width * (parms && parms->scale_x ? parms->scale_x : 1.0f);
    float height = image->height * (parms && parms->scale_y ? parms->scale_y : 1.0f);
    if (!parms) {
        x = (int)x;
        y = (int)y;
    }
    area_t area = { x, y, ceilf(x + width), ceilf(y + height) };
    image_t *it = add(draw_image, &area, sizeof(image_t));
    if (it) {
        memset(it, 0, sizeof(*it));
        it->image = *image;
        it->x = x;
        it->y = y;
        it->scaled = parms != NULL;
        if (parms) {
            it->parms = *parms;
        }
        finish(hash_pixels(image));
    }
}

void canvas_image_part (const surface_t *image, area_t area, int s, int t) {
    s = s < 0 ? 0 : s;
    t = t < 0 ? 0 : t;
    area.x1 = area.x1 - area.x0 > image->width - s ? area.x0 + image->width - s : area.x1;
    area.y1 = area.y1 - area.y0 > image->height - t ? area.y0 + image->height - t : area.y1;
    int x = area.x0 - s, y = area.y0 - t;
    image_t *it = add(draw_image, &area, sizeof(image_t));
    if (it) {
        memset(it, 0, sizeof(*it));
        it->image = *image;
        it->x = x;
        it->y = y;
        finish(hash_pixels(image));
    }
}

bool canvas_begin_picture (surface_t *surface) {
    if (!target || immediate || picture.surface || count == COMMANDS_MAX || data_used > DATA_SIZE - PICTURE_DATA) {
        return false;
    }
    picture.surface = surface;
    picture.had_clip = has_clip;
    picture.count = count;
    picture.data_used = data_used;
    has_clip = false;
    rdpq_attach(surface, NULL);
    return true;
}

void canvas_end_picture (void) {
    draw_batch();
    rdpq_detach();
    has_clip = picture.had_clip;
    count = picture.count;
    data_used = picture.data_used;
    picture.surface = NULL;
}

/** Without the pixels that are still like in a fill with alpha 0. */
static void draw_see_through (const void *arg, const area_t *part) {
    const image_t *it = arg;
    canvas_set_copy_mode(part, true);
    strips_copy(&it->image, part, part->x0 - it->x, part->y0 - it->y);
}

void canvas_picture (const surface_t *surface, int x, int y, uint32_t hash, bool see_through) {
    area_t area = { x, y, x + surface->width, y + surface->height };
    image_t *it = add(see_through ? draw_see_through : draw_image, &area, sizeof(image_t));
    if (it) {
        memset(it, 0, sizeof(*it));
        it->image = *surface;
        it->x = x;
        it->y = y;
        finish(hash);
    }
}

typedef struct {
    rdpq_textparms_t parms;
    float x, y;
    int length;
    char text[];
} text_t;

static void draw_text (const void *arg, const area_t *part) {
    const text_t *it = arg;
    if (fonts_get_body() == FNT_DEFAULT) {
        rdpq_set_mode_standard();       // See render()
        rdpq_text_printn(&it->parms, FNT_DEFAULT, it->x, it->y, it->text, it->length);
        return;
    }
    rdpq_paragraph_t *text = fonts_build(&it->parms, it->text, it->length);
    render(text, it->x, it->y);
    rdpq_paragraph_free(text);
}

/** The styles are in the text as "^" and two digits. */
static void set_page_styles (text_t *it) {
    it->parms.style_id = fonts_page_style(it->parms.style_id);
    for (char *at = it->text; (at = strchr(at, '^')) != NULL;) {
        if (at[1] == '0' && at[2] >= '0' && at[2] < '0' + FONTS_PAGE_STYLES) {
            at[1] = "0123456789ABCDEF"[fonts_page_style(at[2] - '0') >> 4];
            at[2] = "0123456789ABCDEF"[fonts_page_style(at[2] - '0') & 15];
        }
        at += at[1] ? 2 : 1;
    }
}

void canvas_text (const rdpq_textparms_t *parms, float x, float y, const char *text, int length) {
    if (parms->width <= 0 || parms->height <= 0) {
        canvas_paragraph(fonts_build(parms, text, length), x, y, true);
        return;
    }
    area_t area = { x - TEXT_MARGIN, y - TEXT_MARGIN, x + parms->width + TEXT_MARGIN, y + parms->height + TEXT_MARGIN };
    text_t *it = add(draw_text, &area, sizeof(text_t) + length + 1);
    if (it) {
        it->parms = *parms;
        it->parms.disable_aa_fix = true;    // See canvas_paragraph
        it->x = x;
        it->y = y;
        it->length = length;
        memcpy(it->text, text, length);
        it->text[length] = '\0';
        set_page_styles(it);
        finish(0);
    }
}

void canvas_line (menu_font_style_t style, rdpq_align_t align, int x, int y, int width, const char *text, const char *note) {
    size_t length = strlen(text);
    size_t note_length = note ? strlen(note) : 0;
    area_t area = { x - TEXT_MARGIN, y - TEXT_MARGIN, x + width + TEXT_MARGIN, y + fonts_get_line_height() + TEXT_MARGIN };
    line_t *it = length + note_length > 0 ? add(draw_line, &area, sizeof(line_t) + length + note_length + 2) : NULL;
    if (it) {
        *it = (line_t) { .clip = has_clip ? clip : screen(), .x = x, .y = y, .width = width, .style = fonts_page_style(style), .note_style = fonts_page_style(STL_GRAY), .align = align };
        memcpy(it->text, text, length + 1);
        if (note_length > 0) {
            it->note = length + 1;
            memcpy(it->text + it->note, note, note_length + 1);
        }
        finish(0);
    }
}

void canvas_label (const rdpq_paragraph_t *paragraph, uint32_t hash, float x, float y) {
    area_t area = {
        x + paragraph->bbox.x0 - TEXT_MARGIN, y + paragraph->bbox.y0 - TEXT_MARGIN,
        x + paragraph->bbox.x1 + TEXT_MARGIN, y + paragraph->bbox.y1 + TEXT_MARGIN,
    };
    label_t *it = paragraph->nchars > 0 ? add(draw_label, &area, sizeof(label_t)) : NULL;
    if (it) {
        // The address says nothing about the text.
        *it = (label_t) { .clip = has_clip ? clip : screen(), .paragraph = (void *)hash, .x = x, .y = y };
        hash = hash_words(0, it, sizeof(*it));
        it->paragraph = paragraph;
        if (target && !immediate && !picture.surface) {
            drawn[count++].hash = hash;
        } else {
            finish(0);
        }
    }
}

typedef struct {
    rdpq_paragraph_t *paragraph;
    float x, y;
} paragraph_t;

static void draw_paragraph (const void *arg, const area_t *part) {
    const paragraph_t *it = arg;
    render(it->paragraph, it->x, it->y);
}

void canvas_paragraph (rdpq_paragraph_t *paragraph, float x, float y, bool free_after) {
    // It draws an invisible rectangle behind the whole text, for the anti-aliasing of the VI that the menu doesn't use.
    paragraph->flags &= ~RDPQ_PARAGRAPH_FLAG_ANTIALIAS_FIX;

    area_t area = {
        x + paragraph->bbox.x0 - TEXT_MARGIN, y + paragraph->bbox.y0 - TEXT_MARGIN,
        x + paragraph->bbox.x1 + TEXT_MARGIN, y + paragraph->bbox.y1 + TEXT_MARGIN,
    };
    paragraph_t *it = paragraph->nchars > 0 ? add(draw_paragraph, &area, sizeof(paragraph_t)) : NULL;
    if (!it) {
        if (free_after) {
            rdpq_paragraph_free(paragraph);
        }
        return;
    }
    // The address says nothing about the text.
    *it = (paragraph_t) { .x = x, .y = y };
    uint32_t hash = hash_words(0, it, sizeof(*it));
    it->paragraph = paragraph;
    commands[count].paragraph = free_after ? paragraph : NULL;
    if (target && !immediate && !picture.surface) {
        drawn[count++].hash = hash_words(hash, paragraph->chars, paragraph->nchars * sizeof(paragraph->chars[0]));
    } else {
        finish(0);
    }
}
