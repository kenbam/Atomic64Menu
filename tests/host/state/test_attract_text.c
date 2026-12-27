#include "host.h"
#include "libdragon.h"

/* A builder that reads the settings again for each text, like the one of libdragon. It keeps only their address. */
#define FONTS_H__
#define DISCOVER_SHELVES_H__
#define DISCOVER_PLAYED_SECONDS (600)
#define LETTER_WIDTH    (10)
#define LINE_HEIGHT     (20)
enum { FNT_DEFAULT = 1 };
enum { STL_DEFAULT, STL_GREEN, STL_BLUE, STL_YELLOW };
enum { ALIGN_LEFT, ALIGN_CENTER };
enum { WRAP_NONE, WRAP_WORD = 3 };
typedef struct { int16_t width, height; int align, wrap; int16_t line_spacing; } rdpq_textparms_t;
typedef struct { int nlines; int x, y; char text[1024]; } rdpq_paragraph_t;

static const rdpq_textparms_t *parms;
static rdpq_paragraph_t *built;

static void check_parms (void) {
    CHECK(parms->width > 0 && parms->height > 0 && parms->line_spacing == 0);
    CHECK(parms->align == ALIGN_CENTER && parms->wrap == WRAP_WORD);
}

static void rdpq_paragraph_builder_newline (void) {
    check_parms();
    built->x = 0;
    built->y += LINE_HEIGHT + parms->line_spacing;
    built->nlines++;
    strcat(built->text, "\n");
}

static void rdpq_paragraph_builder_begin (const rdpq_textparms_t *new_parms, uint8_t font, rdpq_paragraph_t *layout) {
    CHECK(font == FNT_DEFAULT && !layout);
    parms = new_parms;
    built = calloc(1, sizeof(*built));
    built->nlines = 1;
    check_parms();
}

static void rdpq_paragraph_builder_style (uint8_t style) {
    strcat(built->text, style == STL_YELLOW ? "[yellow]" : style == STL_BLUE ? "[blue]" : "");
}

static void rdpq_paragraph_builder_span (const char *text, int length) {
    check_parms();
    built->x += length * LETTER_WIDTH;
    if (built->x > parms->width) {
        built->nlines++;
    }
    strncat(built->text, text, length);
}

static rdpq_paragraph_t *rdpq_paragraph_builder_end (void) {
    check_parms();
    return built;
}

static void rdpq_paragraph_free (rdpq_paragraph_t *text) { free(text); }

#include "menu/attract_text.c"

static void expect (rdpq_paragraph_t *text, const char *expected) {
    if (strcmp(text->text, expected) != 0) {
        fprintf(stderr, "%s\ninstead of\n%s\n", text->text, expected);
        exit(1);
    }
    free(text);
}

int main (void) {
    expect(attract_text_game("Game", "One line", 1998, "Racing", 1, 4, 0), "[yellow]Game\n[blue]1998  ·  Racing  ·  1-4 players\nOne line");
    expect(attract_text_game("Game", "One\nTwo\nThree", 0, "", 0, 1, 0), "[yellow]Game\n[blue]1 player\nOne\nTwo\nThree");
    expect(attract_text_game("Game", "", 0, "", 0, 0, 0), "[yellow]Game");
    expect(attract_text_game("Game", "Text", 1998, "", 1, 4, 3600), "[yellow]Game\n[blue]1998  ·  You played it for 1h 00m\nText");
    // The last genres go until the details are one line
    expect(attract_text_game("Game", "Text", 1998, "Racing, Role-playing, Strategy, Simulation", 1, 4, 0), "[yellow]Game\n[blue]1998  ·  Racing, Role-playing, Strategy  ·  1-4 players\nText");
    expect(attract_text_question("One\nTwo\nThree"), "[yellow]Which game is this?\nOne\nTwo\nThree");
    return 0;
}
