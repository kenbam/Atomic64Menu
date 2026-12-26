/**
 * @file launch_fact.c
 * @brief A fact about the game below its title while it loads, if there is enough time to read it
 * @ingroup menu
 */

#include <stdlib.h>
#include <string.h>

#include "canvas.h"
#include "facts.h"
#include "fonts.h"
#include "launch_fact.h"
#include "ui_components.h"
#include "ui_components/constants.h"

#define SETTLE_MS       (360)       // Until the cartridge is in front of its slot
#define MEASURE_MS      (150)       // Of loading, to know how long the rest takes
#define SURE            (0.8f)      // Of the time that seems to be left. Nothing may disappear while somebody reads it.
#define TEXT_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define TEXT_WIDTH      (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))
#define LINE_LENGTH     (54)        // Up to 62 fit, but words don't fill the lines
#define LINES           (3)
#define LINE_HEIGHT     (19)

static const char *facts = NULL;    // Until one was picked, or there is no time for any
static unsigned int facts_turn;
static rdpq_paragraph_t *fact = NULL;
static rspq_block_t *drawing = NULL;    // Of the fact, for a scene
static int drawn_y;
static uint64_t started;
static struct {
    const char *message;
    float progress;
    uint64_t time;                  // 0 before the first one
} measured;


void launch_fact_begin (const char *text, unsigned int turn) {
    launch_fact_end();
    facts = text[0] ? text : NULL;
    facts_turn = turn;
    started = get_ticks_ms();
    measured.time = 0;
}

static void pick (float seconds, int lines) {
    char text[FACT_LENGTH];
    if (!facts_pick(facts, facts_turn, seconds, lines * LINE_LENGTH, NULL, text)) {
        return;
    }
    char *escaped = ui_components_text_escape(text);
    const char *shown = escaped ? escaped : text;
    fact = fonts_build(&(rdpq_textparms_t) {
        .style_id = STL_DEFAULT, .width = TEXT_WIDTH, .height = LINES * LINE_HEIGHT, .align = ALIGN_CENTER, .wrap = WRAP_WORD,
    }, shown, strlen(shown));
    free(escaped);
}

void launch_fact_update (float progress, const char *message) {
    uint64_t now = get_ticks_ms();
    if (!facts || now - started < SETTLE_MS) {
        return;
    }
    if (measured.time == 0 || measured.message != message) {
        measured.message = message;
        measured.progress = progress;
        measured.time = now;
    } else if (now - measured.time >= MEASURE_MS && progress > measured.progress) {
        float seconds = SURE * (1.0f - progress) * (now - measured.time) / (progress - measured.progress) / 1000.0f;
        pick(seconds, message ? LINES - 1 : LINES);
        // What comes after the message may take longer.
        measured.time = 0;
        if (fact || !message) {
            facts = NULL;
        }
    }
}

void launch_fact_draw (int title_y) {
    if (fact) {
        canvas_paragraph(fact, TEXT_X, title_y + 24, false);
    }
}

static void free_drawing (void *block) {
    rspq_block_free(block);
}

static void forget_drawing (void) {
    if (drawing) {
        rdpq_call_deferred(free_drawing, drawing);
        drawing = NULL;
    }
}

void launch_fact_draw_scene (int title_y, bool has_note) {
    if (!fact) {
        return;
    }
    int y = title_y + (has_note ? 42 : 24);
    if (!drawing || y != drawn_y) {
        forget_drawing();
        drawn_y = y;
        rspq_block_begin();
        rdpq_paragraph_render(fact, TEXT_X, y);
        drawing = rspq_block_end();
    }
    rspq_block_run(drawing);
}

static void free_fact (void *paragraph) {
    rdpq_paragraph_free(paragraph);
}

void launch_fact_end (void) {
    facts = NULL;
    forget_drawing();
    if (fact) {
        canvas_call_deferred(free_fact, fact);      // The last frame may still draw it
        fact = NULL;
    }
}
