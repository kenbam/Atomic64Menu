#include <stdint.h>

#include "host.h"
#include "libdragon.h"

/* The lines of a label, with letters that are all 7 pixels wide, or 3 for the narrow ones. */
#define LOOK_DRAW_H__
#define UTILS_H__
#define MIN(a, b)   ((a) < (b) ? (a) : (b))
typedef struct { int unused; } type_t;
static int look_text_width (const type_t *type, const char *text);

#include "menu/looks/look_label_lines.c"

static int look_text_width (const type_t *type, const char *text) {
    int width = 0;
    for (; *text; text++) {
        width += (*text & 0xC0) == 0x80 ? 0 : strchr("iIlj1.'! ", *text) ? 3 : 7;
    }
    return width;
}

static char shown[LABEL_LINES * LABEL_LINE_SIZE];

/** The lines with "/" between them. */
static const char *split (int width, const char *name) {
    char lines[LABEL_LINES][LABEL_LINE_SIZE];
    int count = look_label_lines(NULL, width, LABEL_LINES, name, lines);
    shown[0] = '\0';
    for (int i = 0; i < count; i++) {
        CHECK(lines[i][0]);
        strcat(strcat(shown, i ? "/" : ""), lines[i]);
    }
    return shown;
}

#define IS(width, name, wanted) do { if (strcmp(split(width, name), wanted) != 0) { fprintf(stderr, "%s: %s\n", name, shown); exit(1); } } while (0)

int main (void) {
    IS(56, "Ys", "Ys");
    IS(56, "Streets of Rage", "Streets/of Rage");
    IS(56, "EarthBound", "Earth/Bound");
    IS(56, "Shantae", "Shantae");
    IS(56, "Castlevania - Symphony of the Endless Night", "Castleva-/nia/Symphony/of the");
    IS(80, "Metroid II - Return of Samus", "Metroid II/Return of/Samus");
    IS(56, "Donkey Kong Country 2 - Diddy's Kong Quest", "Donkey/Kong/Country/2");
    // Short words that are too wide are broken too, and one without a place for it stays whole.
    IS(36, "Punch-Out!!", "Pun-/ch-/Out!!");
    IS(30, "Swamp Thing", "Swa-/mp/Thing");
    IS(24, "Worms", "Wo-/rms");
    IS(20, "Mmm", "Mmm");
    IS(56, "22 Games", "22 Games");
    // A number comes after whole words only.
    IS(42, "Action Man Red Searches X", "Action/Man/Red X");

    // No name of four letters or more is empty, whatever is in it.
    static const char letters[] = "aaeeiioourstlnmhpcBSM  --'2IV\xC3\xA9";
    srand(1);
    for (int i = 0; i < 200000; i++) {
        char name[90];
        int length = 4 + (rand() % 80);
        for (int j = 0; j < length; j++) {
            name[j] = letters[rand() % (sizeof(letters) - 1)];
        }
        memcpy(name, "Abcd", 4);
        name[length] = '\0';
        CHECK(split(20 + (rand() % 80), name)[0]);
    }
    return 0;
}
