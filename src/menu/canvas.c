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
#include "text_batch.h"
#include "utils/memory.h"

#define COMMANDS_MAX        (256)
#define DATA_SIZE           (16 * 1024)
#define BUFFERS_MAX         (3)
#define DEFERRED_MAX        (16)
#define RAW_SIZE            (24 * 1024) // For one frame. What doesn't fit is drawn by libdragon, which takes longer
#define BLOCKS_MAX          (12)        // For one frame
#define SENDINGS_MAX        (128)
#define BLOCK_RESERVE       (96 * 1024) // More than any single command needs in a block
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
static const void *last_shown = NULL;

static command_t commands[COMMANDS_MAX];
static drawn_t drawn[COMMANDS_MAX];
static int count = 0;
static uint8_t data[DATA_SIZE] __attribute__((aligned(8)));
static size_t data_used = 0;

static content_t contents[BUFFERS_MAX];
static content_t *drawing = NULL;       // What is drawn in blocks
static bool recording = false;
static bool memory_is_short = false;    // The rest of the frame is drawn directly

/** What the RSP gets when all of the frame is ready. While the RDP draws, everything else takes much longer. */
static struct {
    rspq_block_t *block;
    void *raw;                          // To run after the block, or NULL
    int raw_size;
    area_t part;                        // Where it draws
} sendings[SENDINGS_MAX];
static int sending_count = 0;
static int next_content = 0;

static content_t background_content;
static surface_t background;
static rspq_block_t *copy_mode = NULL;
#ifdef CANVAS_WITHOUT_BACKGROUND
static bool background_failed = true;
#else
static bool background_failed = false;
#endif
static int background_count = 0;        // Commands that are in the background

static area_t clip;
static bool has_clip = false;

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
    uint8_t style, align;
    int16_t note;               // Where it starts in the text, 0 for none
    char text[];
} line_t;

static area_t batch_clip;       // Of the lines in the batch
static area_t batch_visible;
static bool batch_needs_libdragon;

static void end_recording (void) {
    if (recording) {
        recording = false;
        rspq_block_t *block = rspq_block_end();
        drawing->blocks[drawing->block_count++] = block;
        sendings[sending_count].block = block;
        sendings[sending_count++].raw = NULL;
    }
}

static void send (void) {
    end_recording();
    if (rdpq_get_attached() == NULL) {
        rdpq_attach(target, NULL);
    }
    for (int i = 0; i < sending_count; i++) {
        if (sendings[i].raw) {
            const area_t *part = &sendings[i].part;
            rdpq_set_scissor(part->x0, part->y0, part->x1, part->y1);
        }
        rspq_block_run(sendings[i].block);
        if (sendings[i].raw) {
            rdpq_exec(sendings[i].raw, sendings[i].raw_size);
        }
    }
    sending_count = 0;
}

/**
 * libdragon stops the console when a block runs out of memory, and drawing can't be taken back halfway.
 * So look before every command, and send what there is when memory gets short. The rest is then drawn directly.
 */
static void check_recording (void) {
    if (!drawing || memory_is_short) {
        return;
    }
    if (!memory_is_free(BLOCK_RESERVE) || (!recording && drawing->block_count == BLOCKS_MAX)) {
        memory_is_short = true;
        send();
    } else if (!recording) {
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
    if (sending_count + 1 == SENDINGS_MAX) {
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
    void *raw = batch_needs_libdragon ? NULL : add_raw(text_batch_count() * TEXT_BATCH_CHAR_BYTES);
    if (!raw) {
        return false;
    }
    text_run_t runs[TEXT_RUNS_MAX];
    int count = text_batch_put(raw, runs);
    for (int i = 0; i < count; i++) {
        add_sending(runs[i].setup, runs[i].commands, runs[i].size, &batch_visible);
    }
    if (memory_is_short) {
        send();
    }
    return count > 0;
}

static void draw_batch (void) {
    if (text_batch_count() > 0 && !put_batch()) {
        check_recording();
        rdpq_set_scissor(batch_visible.x0, batch_visible.y0, batch_visible.x1, batch_visible.y1);
        text_batch_draw();
    }
}

static void draw_line (const void *arg, const area_t *part) {
    const line_t *it = arg;
    const char *note = it->note ? it->text + it->note : NULL;
    const line_layout_t *line = line_layout_get(it->align, it->width, it->text, note);
    if (!line) {
        draw_batch();
        check_recording();
        rdpq_set_scissor(part->x0, part->y0, part->x1, part->y1);
        rdpq_paragraph_t *paragraph = line_layout_build(it->style, it->align, it->width, it->text, note);
        rdpq_paragraph_render(paragraph, it->x, it->y);
        rdpq_paragraph_free(paragraph);
        return;
    }

    if (line->count == 0) {
        return;
    }
    if (text_batch_count() > 0 && (batch_needs_libdragon != line->needs_libdragon || memcmp(&batch_clip, &it->clip, sizeof(area_t)) != 0)) {
        draw_batch();
    }
    if (!text_batch_add(line, it->x, it->y, it->style)) {
        draw_batch();
        text_batch_add(line, it->x, it->y, it->style);
    }
    if (text_batch_count() == line->count) {
        batch_clip = it->clip;
        batch_needs_libdragon = line->needs_libdragon;
        batch_visible = *part;
    }
    batch_visible = area_join(&batch_visible, part);
}

static void run (const command_t *command, const area_t *area, const area_t *part) {
    area_t visible = *area;
    if (area_intersect(&visible, part)) {
        if (command->draw == draw_line) {
            draw_line(command->data, &visible);
            return;
        }
        draw_batch();
        check_recording();
        rdpq_set_scissor(visible.x0, visible.y0, visible.x1, visible.y1);
        command->draw(command->data, &visible);
    }
}

static void reset_scissor (void) {
    rdpq_set_scissor(0, 0, display_get_width(), display_get_height());
}

static void copy_image (const surface_t *image, int x, int y, const area_t *part) {
    rdpq_set_mode_copy(false);
    rdpq_tex_blit(image, part->x0, part->y0, &(rdpq_blitparms_t) {
        .s0 = part->x0 - x,
        .t0 = part->y0 - y,
        .width = part->x1 - part->x0,
        .height = part->y1 - part->y0,
    });
}

static void copy_background (const area_t *part) {
    int size = image_copy_get_size(part);
    void *raw = add_raw(size);
    if (raw) {
        image_copy_put(raw, &background, part);
        add_sending(copy_mode, raw, size, part);
        if (memory_is_short) {
            send();
        }
        return;
    }
    check_recording();
    rdpq_set_scissor(part->x0, part->y0, part->x1, part->y1);
    copy_image(&background, 0, 0, part);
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

static void draw_damage (const damage_t *damage, int first, int last) {
    for (int i = 0; i < damage->count; i++) {
        const area_t *part = &damage->areas[i];
        if (first > 0) {
            copy_background(part);
        }
        for (int j = first; j < last; j++) {
            run(&commands[j], &drawn[j].area, part);
        }
        draw_batch();
    }
}

static bool update_background (void) {
    if (background_count == 0 || canvas_draws_everything) {
        return false;
    }
    if (!background.buffer) {
        if (background_failed || !is_memory_expanded()) {
            return false;
        }
        background = surface_alloc(FMT_RGBA16, display_get_width(), display_get_height());
        background_failed = !background.buffer;
        if (background_failed) {
            return false;
        }
        rspq_block_begin();
        rdpq_set_mode_copy(false);
        copy_mode = rspq_block_end();
    }
    damage_t damage;
    find_damage(&damage, &background_content, background_count);
    if (damage.count > 0) {
        rdpq_attach(&background, NULL);
        draw_damage(&damage, 0, background_count);
        rdpq_detach();
        remember(&background_content, background_count);
    }
    return true;
}

#ifdef CANVAS_CHECK
/** Draw the whole frame somewhere else and compare. */
static void check (void) {
    static surface_t expected;
    if (!expected.buffer) {
        expected = surface_alloc(FMT_RGBA16, target->width, target->height);
        assertf(expected.buffer, "No memory for the check");
    }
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

static content_t *find_content (const void *buffer) {
    for (int i = 0; i < BUFFERS_MAX; i++) {
        if (contents[i].buffer == buffer) {
            return &contents[i];
        }
    }
    return NULL;
}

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

void canvas_begin (surface_t *display) {
    assertf(!target, "canvas_begin twice");
    target = display;
    immediate = false;
    has_clip = false;
}

void canvas_show (void) {
    remote_end_step("build");
    if (immediate) {
        reset_scissor();
        rdpq_detach_show();
        forget_buffer(target->buffer);
    } else {
        bool has_background = update_background();
        content_t *content = find_content(target->buffer);
        if (!content) {
            // The display was opened again. The block can still be in use for the buffer that had this place.
            rspq_wait();
            content = &contents[next_content];
            next_content = (next_content + 1) % BUFFERS_MAX;
            content->buffer = target->buffer;
            content->known = false;
        }
        damage_t damage;
        find_damage(&damage, content, count);
        // The queue is short, and filling it directly means waiting for the RDP. The old blocks aren't used any more, like the buffer.
        // rspq_block_begin_reuse() writes past the end of its memory when fonts load their textures.
        while (content->block_count > 0) {
            rspq_block_free(content->blocks[--content->block_count]);
        }
        if (!content->raw && memory_is_free(RAW_SIZE + BLOCK_RESERVE)) {
            content->raw = memalign(16, RAW_SIZE);
        }
        content->raw_used = 0;
        text_batch_start_frame();
        drawing = content;
        memory_is_short = false;
        draw_damage(&damage, has_background ? background_count : 0, count);
        send();
        drawing = NULL;
        // Until another buffer is used, the RSP puts the next commands into the free end of the block, even after it was freed.
        static uint64_t nothing[2] __attribute__((aligned(16))) = { 0xC000000000000000, 0xC000000000000000 };
        data_cache_hit_writeback(nothing, sizeof(nothing));
        rdpq_exec(nothing, sizeof(nothing));
        reset_scissor();
        remote_end_step("draw");
#ifdef CANVAS_CHECK
        check();
#endif
        rdpq_detach_show();
        remember(content, count);
    }
    last_shown = target->buffer;
    target = NULL;
    has_clip = false;
    reset();
    for (int i = 0; i < deferred_count; i++) {
        rdpq_call_deferred(deferred[i].function, deferred[i].arg);
    }
    deferred_count = 0;
}

void canvas_end_background (void) {
    if (target && !immediate) {
        background_count = count;
    }
}

void canvas_forget (void) {
    for (int i = 0; i < BUFFERS_MAX; i++) {
        contents[i].known = false;
    }
    background_content.known = false;
}

void canvas_check_frame (const surface_t *display) {
    if (last_shown != display->buffer) {
        forget_buffer(display->buffer);
    }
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
    if (target && !immediate && (count == COMMANDS_MAX || data_used + size > DATA_SIZE)) {
        stop_noting();
    }
    if (!target || immediate) {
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

typedef struct {
    surface_t image;
    float x, y;
    rdpq_blitparms_t parms;
    bool scaled;
} image_t;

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

typedef struct {
    rdpq_textparms_t parms;
    float x, y;
    int length;
    char text[];
} text_t;

static void draw_text (const void *arg, const area_t *part) {
    const text_t *it = arg;
    rdpq_text_printn(&it->parms, FNT_DEFAULT, it->x, it->y, it->text, it->length);
}

void canvas_text (const rdpq_textparms_t *parms, float x, float y, const char *text, int length) {
    if (parms->width <= 0 || parms->height <= 0) {
        canvas_paragraph(rdpq_paragraph_build(parms, FNT_DEFAULT, text, &length), x, y, true);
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
        finish(0);
    }
}

void canvas_line (menu_font_style_t style, rdpq_align_t align, int x, int y, int width, const char *text, const char *note) {
    size_t length = strlen(text);
    size_t note_length = note ? strlen(note) : 0;
    area_t area = { x - TEXT_MARGIN, y - TEXT_MARGIN, x + width + TEXT_MARGIN, y + fonts_get_line_height() + TEXT_MARGIN };
    line_t *it = length + note_length > 0 ? add(draw_line, &area, sizeof(line_t) + length + note_length + 2) : NULL;
    if (it) {
        *it = (line_t) { .clip = has_clip ? clip : screen(), .x = x, .y = y, .width = width, .style = style, .align = align };
        memcpy(it->text, text, length + 1);
        if (note_length > 0) {
            it->note = length + 1;
            memcpy(it->text + it->note, note, note_length + 1);
        }
        finish(0);
    }
}

typedef struct {
    rdpq_paragraph_t *paragraph;
    float x, y;
} paragraph_t;

static void draw_paragraph (const void *arg, const area_t *part) {
    const paragraph_t *it = arg;
    rdpq_paragraph_render(it->paragraph, it->x, it->y);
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
    if (target && !immediate) {
        drawn[count++].hash = hash_words(hash, paragraph->chars, paragraph->nchars * sizeof(paragraph->chars[0]));
    } else {
        finish(0);
    }
}
