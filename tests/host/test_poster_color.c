// Goes through every ground that Poster can take and checks that the buttons and the small texts on it can be read.
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint8_t r, g, b, a;
} color_t;
typedef struct rdpq_textparms_s rdpq_textparms_t;     // For fonts.h
typedef struct rdpq_paragraph_s rdpq_paragraph_t;
#define RGBA32(r, g, b, a) ((color_t) { (r), (g), (b), (a) })
#define color_to_packed32(c) (((uint32_t)(c).r << 24) | ((c).g << 16) | ((c).b << 8) | (c).a)

#include "looks/key_color.h"
#include "looks/poster_color.h"

// As in .claude/agents/review-design.md. Neither black nor white gets 4.5 on every ground.
#define READABLE        (4.2)
#define READABLE_QUIET  (3.0)

static const color_t colors[] = POSTER_COLORS;
static int failed;

static double linear (int c) {
    double v = c / 255.0;
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}

/** The exact one of WCAG. The menu calculates it in a shorter way. */
static double exact_contrast (color_t a, color_t b) {
    double la = (0.2126 * linear(a.r)) + (0.7152 * linear(a.g)) + (0.0722 * linear(a.b)) + 0.05;
    double lb = (0.2126 * linear(b.r)) + (0.7152 * linear(b.g)) + (0.0722 * linear(b.b)) + 0.05;
    return la > lb ? la / lb : lb / la;
}

static void check (const char *what, color_t text, color_t behind, color_t ground, double least) {
    double is = exact_contrast(text, behind);
    if (is < least && failed++ < 20) {
        printf("%s: %.2f on the ground %d %d %d\n", what, is, ground.r, ground.g, ground.b);
    }
}

static void check_ground (color_t ground) {
    static const char *texts[] = { "text", "fact", "quiet text" };
    for (int i = 0; i < 3; i++) {
        check(texts[i], colors[ink_on(ground, AUTO + i)], ground, ground, i ? READABLE_QUIET : READABLE);
    }
    color_t bar = is_bright(ground) ? black : white;
    check("text on the bar", colors[ink_on(ground, ON_BAR)], bar, ground, READABLE);

    static const char *keys[] = { "A", "B", "START", "R", "Z", "L", "◀ ▶", "C▲" };
    for (int i = 0; i < 16; i++) {
        const char *key = keys[i / 2];
        color_t plain = key_color(key, i & 1), color = poster_key_color(plain, ground);
        check(key, colors[key_letter_style(key, i & 1)], color, ground, READABLE);
        if (key[0] == 'C' && !(i & 1)) {
            assert(color_to_packed32(color) == color_to_packed32(plain));       // As on the controller
        }
    }
}

int main (void) {
    check_ground(black);
    // Finer than the 32 steps of a cover
    for (int r = 0; r < 256; r += 5) {
        for (int g = 0; g < 256; g += 5) {
            for (int b = 0; b < 256; b += 5) {
                check_ground(print_color(RGBA32(r, g, b, 255)));
            }
        }
    }
    if (failed) {
        printf("%d can't be read\n", failed);
    }
    return failed > 0;
}
