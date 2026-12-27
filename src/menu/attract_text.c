/**
 * @file attract_text.c
 * @brief The text below the box in Attract Mode
 * @ingroup menu
 */

#include <stdio.h>
#include <string.h>

#include <libdragon.h>

#include "attract_text.h"
#include "discover_shelves.h"
#include "fonts.h"
#include "time_text.h"

#define TEXT_HEIGHT     (96)

static void add_text (int style, const char *text) {
    rdpq_paragraph_builder_style(style);
    rdpq_paragraph_builder_span(text, strlen(text));
}

static void add_lines (int style, const char *text) {
    while (*text) {
        size_t length = strcspn(text, "\n");
        rdpq_paragraph_builder_newline();
        rdpq_paragraph_builder_style(style);
        rdpq_paragraph_builder_span(text, length);
        text += length + (text[length] == '\n');
    }
}

static void begin_text (void) {
    // The builder keeps the address.
    static const rdpq_textparms_t parms = { .width = ATTRACT_TEXT_WIDTH, .height = TEXT_HEIGHT, .align = ALIGN_CENTER, .wrap = WRAP_WORD };
    rdpq_paragraph_builder_begin(&parms, FNT_DEFAULT, NULL);
}

static bool fits_in_line (const char *text) {
    begin_text();
    add_text(STL_DEFAULT, text);
    rdpq_paragraph_t *paragraph = rdpq_paragraph_builder_end();
    bool fits = paragraph->nlines <= 1;
    rdpq_paragraph_free(paragraph);
    return fits;
}

static void add_detail (char *details, size_t size, const char *text) {
    size_t length = strlen(details);
    snprintf(details + length, size - length, "%s%s", length && text[0] ? "  ·  " : "", text);
}

rdpq_paragraph_t *attract_text_game (const char *title, const char *hook, int year, const char *genres, int players_min, int players_max, uint32_t played) {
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
    return rdpq_paragraph_builder_end();
}

rdpq_paragraph_t *attract_text_question (const char *clue) {
    begin_text();
    add_text(STL_YELLOW, "Which game is this?");
    add_lines(STL_DEFAULT, clue);
    return rdpq_paragraph_builder_end();
}
