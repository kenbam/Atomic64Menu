/**
 * @file look_text.c
 * @brief Text of the looks. It is laid out once and kept.
 * @ingroup menu
 */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../canvas.h"
#include "look_draw.h"
#include "utils/utils.h"

#define ENTRIES         (256)
#define TRIES           (24)        // Places where a text can be. A screen has up to 100 texts.
#define FREE_PER_FRAME  (4)
#define KEEP_FRAMES     (120)
#define TEXT_MAX        (400)
#define LINE_MAX        (1200)      // libdragon stops at 2048 pixels
#define LABEL_CHARS     (256)
#define LABEL_LINES     (4)
#define LABEL_LINE_CHARS (40)

typedef struct {
    uint32_t key;       // Without its color
    uint32_t used;
    int color;
    rdpq_paragraph_t *text;
    int width;          // Of a line with all of its text
    bool is_cut;
} entry_t_;

static entry_t_ *entries = NULL;         // Only while a look is open
static uint32_t frame = 1;

bool look_text_open (void) {
    entries = entries ? entries : calloc(ENTRIES, sizeof(*entries));
    return entries != NULL;
}

void look_text_close (void) {
    look_text_free(true);
    free(entries);
    entries = NULL;
}

void look_text_free (bool all) {
    if (!entries) {
        return;
    }
    frame++;
    for (int i = 0; i < (all ? ENTRIES : FREE_PER_FRAME); i++) {
        entry_t_ *it = &entries[((all ? 0 : frame * FREE_PER_FRAME) + i) % ENTRIES];
        if (it->text && (all || frame - it->used > KEEP_FRAMES)) {
            rdpq_paragraph_free(it->text);
            *it = (entry_t_) { 0 };
        }
    }
}

static int get_ink (int color, float x, float y) {
    return look_active->ink ? look_active->ink(color, x, y) : color;
}

/** Also the letters with accents, which toupper leaves alone. */
static const char *change_case (const type_t *type, const char *text, char *out, size_t size) {
    if (!type->upper) {
        return text;
    }
    size_t i = 0;
    for (; text[i] && i < size - 1; i++) {
        uint8_t c = text[i];
        bool accent = i > 0 && (uint8_t)text[i - 1] == 0xC3 && c >= 0xA0 && c <= 0xBE && c != 0xB7;
        out[i] = accent || (c >= 'a' && c <= 'z') ? c - 0x20 : c;
    }
    out[i] = '\0';
    return out;
}

static rdpq_paragraph_t *lay_out (const type_t *type, int color, int width, int height, rdpq_textwrap_t wrap, const char *text, int length) {
    const uint8_t *styles = fonts_set_page_styles(NULL);    // The color is what it says.
    fonts_begin_font(FNT_LOOK + type->font, &(rdpq_textparms_t) {
        .style_id = color, .width = width, .height = height, .wrap = wrap, .line_spacing = type->spacing, .disable_aa_fix = true,
        .align = height ? type->align : ALIGN_LEFT,
    });
    fonts_add(color, text, length);
    fonts_set_page_styles(styles);
    return fonts_end();
}

static int count_letters (const char *text, int length) {
    int count = 0;
    for (int i = 0; i < length; i++) {
        count += (uint8_t)text[i] > ' ' && (text[i] & 0xC0) != 0x80;
    }
    return count;
}

static int measure (const type_t *type, const char *text, int length) {
    rdpq_paragraph_t *line = lay_out(type, STL_DEFAULT, LINE_MAX, 0, WRAP_NONE, text, length);
    int width = line->nchars ? ceilf(line->bbox.x1) : 0;
    rdpq_paragraph_free(line);
    return width;
}

/** Words that are wider than the whole block get a place to break, after a hyphen if there is one. */
static void break_words (const type_t *type, int width, const char *text, char *out, size_t size) {
    size_t at = 0;
    int hyphen = measure(type, "-", 1) + 2, room = width - 4;     // Letters are a bit wider than what is seen of them.
    while (*text && at + 1 < size) {
        int length = strcspn(text, " ");
        int part = length;
        while (part > 1 && measure(type, text, part) > room - (part < length ? hyphen : 0)) {
            do {
                part--;
            } while (part > 1 && (text[part] & 0xC0) == 0x80);
        }
        bool is_broken = part < length;
        bool adds_hyphen = is_broken;
        for (int i = part; is_broken && i > 1; i--) {
            if (text[i - 1] == '-' || (i > 2 && islower((uint8_t)text[i - 1]) && isupper((uint8_t)text[i]))) {
                part = i;
                adds_hyphen = text[i - 1] != '-';
                break;
            }
        }
        part = MIN(part, (int)(size - at) - 3);
        if (part <= 0 && length > 0) {
            break;
        }
        memcpy(out + at, text, part);
        at += part;
        text += part;
        if (adds_hyphen) {
            out[at++] = '-';
        }
        if (is_broken || *text == ' ') {
            out[at++] = ' ';
        }
        text += !is_broken && *text == ' ';
    }
    out[at] = '\0';
}

/** Words that don't fit any more are left out without a sign, so end with dots instead. */
static rdpq_paragraph_t *lay_out_block (const type_t *type, int color, int width, int height, const char *text, bool only_whole, bool *is_cut) {
    char shorter[TEXT_MAX + 4];
    // Some fonts have the dots at half height, and leave them out.
    const char *dots = rdpq_font_get_glyph_index(rdpq_text_get_font(FNT_LOOK + type->font), 0x2026) < 0 ? "..." : "…";
    int length = strlen(text);
    rdpq_paragraph_t *block = lay_out(type, color, width, height, WRAP_WORD, text, length);
    int missing = count_letters(text, length) - block->nchars;
    char broken[TEXT_MAX];
    if (missing > 0 && length < TEXT_MAX / 2) {
        break_words(type, width, text, broken, sizeof(broken));
        text = broken;
        length = strlen(text);
        rdpq_paragraph_free(block);
        block = lay_out(type, color, width, height, WRAP_WORD, text, length);
        missing = count_letters(text, length) - block->nchars;
    }
    *is_cut = missing > 0;
    for (int tries = 0; missing > 0 && !only_whole && tries < 12 && length > 1; tries++) {
        length = MIN(length - 1, TEXT_MAX);
        for (int skipped = 1; length > 1 && (skipped < missing || text[length] != ' '); length--) {
            skipped++;
        }
        while (length > 1 && strchr(" ,.;:-", text[length - 1])) {
            length--;
        }
        memcpy(shorter, text, length);
        strcpy(shorter + length, dots);
        rdpq_paragraph_free(block);
        block = lay_out(type, color, width, height, WRAP_WORD, shorter, length + 3);
        missing = count_letters(shorter, length + 3) - block->nchars;
    }
    return block;
}

/** The same text in another color, a lot faster than to lay it out again. */
static bool copy (entry_t_ *entry, const entry_t_ *from, int color) {
    size_t size = sizeof(*from->text) + ((from->text->nchars + 1) * sizeof(from->text->chars[0]));      // The last one is the end.
    rdpq_paragraph_t *text = malloc(size);
    if (!text) {
        return false;
    }
    memcpy(text, from->text, size);
    text->capacity = text->nchars;
    for (int i = 0; i < text->nchars; i++) {
        text->chars[i].style_id = color;
    }
    entry->text = text;
    entry->width = from->width;
    entry->is_cut = from->is_cut;
    return true;
}

/** Not in get(): the compiler fills an array like this one, which takes longer than finding a text that is there already. */
static __attribute__((noinline)) void make (entry_t_ *entry, const type_t *type, int color, int width, int height, const char *text, bool only_whole) {
    char changed[TEXT_MAX];
    text = change_case(type, text, changed, sizeof(changed));
    if (height) {
        entry->text = lay_out_block(type, color, width, height, text, only_whole, &entry->is_cut);
    } else {
        entry->is_cut = width < LINE_MAX;
        entry->text = lay_out(type, color, width, 0, entry->is_cut ? WRAP_ELLIPSES : WRAP_NONE, text, strlen(text));
        entry->width = entry->text->nchars ? ceilf(entry->text->bbox.x1) : 0;
    }
}

static entry_t_ *get (const type_t *type, int color, int width, int height, const char *text, bool only_whole) {
    if (!height && width < LINE_MAX) {
        // Most lines aren't cut, so one layout is enough for any width.
        entry_t_ *full = get(type, color, LINE_MAX, 0, text, false);
        if (!full || full->width <= width) {
            return full;
        }
    }
    uint32_t key = look_hash(text) ^ ((((type->font * 16) + 1) * 0x9E3779B1) + (width * 0x85EBCA6B) + (height * 0xC2B2AE35) + (type->spacing * 77) + (height ? type->align * 7 : 0) + type->upper + (only_whole * 13));
    entry_t_ *oldest = NULL;
    const entry_t_ *other = NULL;
    for (int i = 0; i < TRIES; i++) {
        entry_t_ *it = &entries[(((key * 0x9E3779B1) >> 16) + i) % ENTRIES];
        if (it->text && it->key == key) {
            if (it->color == color) {
                it->used = frame;
                return it;
            }
            other = it;
        }
        if (!oldest || (oldest->text && (!it->text || it->used < oldest->used))) {
            oldest = it;
        }
    }
    if (oldest->text) {
        if (oldest->used == frame) {
            return NULL;        // All of them are in this frame.
        }
        if (oldest != other) {
            rdpq_paragraph_free(oldest->text);
            oldest->text = NULL;
        }
    }
    entry_t_ made = { .key = key, .used = frame, .color = color };
    if (!other || !copy(&made, other, color)) {
        make(&made, type, color, width, height, text, only_whole);
    }
    if (oldest->text) {
        rdpq_paragraph_free(oldest->text);      // It was the other one
    }
    *oldest = made;
    return oldest;
}

static void draw (const entry_t_ *it, float x, float y) {
    if (it->text->nchars <= LABEL_CHARS) {
        canvas_label(it->text, it->key ^ (it->color * 0x9E3779B1), floorf(x + 0.5f), floorf(y + 0.5f));
    } else {
        canvas_paragraph(it->text, floorf(x + 0.5f), floorf(y + 0.5f), false);
    }
}

int look_text (const type_t *type, int color, float x, float y, int width, const char *text) {
    if (!text[0] || width <= 0) {
        return 0;
    }
    const entry_t_ *it = get(type, get_ink(color, x, y), width, 0, text, false);
    if (!it) {
        return 0;
    }
    int drawn = it->text->nchars ? ceilf(it->text->bbox.x1) : 0;
    if (type->align != ALIGN_LEFT) {
        x += type->align == ALIGN_CENTER ? (width - drawn) / 2 : width - drawn;
    }
    draw(it, x, y);
    return drawn;
}

int look_text_note (const type_t *type, int color, float x, float y, int width, const char *text, const char *note) {
    if (!note[0]) {
        return look_text(type, color, x, y, width, text);
    }
    const type_t *small = &look_active->detail;
    int note_width = look_text_width(small, note);
    int gap = 8;
    if (width - note_width - gap < width / 3) {
        note_width = MAX(0, (width * 2 / 3) - gap);
    }
    int drawn = look_text(type, color, x, y, width - note_width - gap, text);
    type_t left = *small;
    left.align = ALIGN_LEFT;
    return drawn + gap + look_text(&left, color == type->color ? small->color : color, x + drawn + gap, y, note_width + 1, note);
}

int look_text_whole (const type_t *type, int color, float x, float y, int width, int height, const char *text) {
    const entry_t_ *it = text[0] && width > 0 && height > 0 ? get(type, get_ink(color, x, y), width, height, text, true) : NULL;
    if (!it || it->is_cut) {
        return 0;
    }
    draw(it, x, y);
    return ceilf(it->text->bbox.y1);
}

int look_text_block (const type_t *type, int color, float x, float y, int width, int height, const char *text) {
    if (!text[0] || width <= 0 || height <= 0) {
        return 0;
    }
    const entry_t_ *it = get(type, get_ink(color, x, y), width, height, text, false);
    if (!it) {
        return 0;
    }
    if (x >= 0) {
        draw(it, x, y);
    }
    return ceilf(it->text->bbox.y1);
}

static bool is_vowel (char c) {
    return c && strchr("aeiouyAEIOUY", c);
}

/** Where to break a word that is wider than a line: behind a hyphen, before a capital, or between two syllables with three letters each. */
static int break_word (const type_t *type, int width, const char *word, bool *adds_hyphen) {
    int length = strlen(word), syllable = 0, any = 0;
    char part[LABEL_LINE_CHARS + 2];
    for (int i = MIN(length - 2, LABEL_LINE_CHARS - 1); i > 1; i--) {
        if ((word[i] & 0xC0) == 0x80) {
            continue;
        }
        char before = word[i - 1];
        bool is_clean = before == '-' || (islower((uint8_t)before) && isupper((uint8_t)word[i]));
        bool is_syllable = !is_vowel(word[i]) && is_vowel(word[i + (word[i + 1] == 'h' ? 2 : 1)]) && !(word[i] == 'h' && strchr("cpst", before));
        if (!is_clean && (syllable || (any && !is_syllable) || i < 3 || i > length - 3)) {
            continue;
        }
        snprintf(part, sizeof(part), "%.*s%s", i, word, is_clean ? "" : "-");
        if (look_text_width(type, part) > width) {
            continue;
        }
        if (is_clean) {
            *adds_hyphen = false;
            return i;
        }
        any = any ? any : i;
        syllable = is_syllable ? i : 0;
    }
    *adds_hyphen = true;
    return syllable ? syllable : any;
}

void look_text_label (const type_t *type, int color, area_t area, int line_height, const char *text) {
    char lines[LABEL_LINES][LABEL_LINE_CHARS + 2] = { { 0 } };
    int width = area.x1 - area.x0, most = MIN(LABEL_LINES, (area.y1 - area.y0) / line_height), line = 0, letters = 0, x = 0;
    int space = look_text_width(type, "- -") - (2 * look_text_width(type, "-"));
    const char *rest = text + strspn(text, " ");
    while (*rest && line < most) {
        char word[LABEL_LINE_CHARS + 1];
        int length = MIN(strcspn(rest, " "), sizeof(word) - 1), used = length;
        snprintf(word, sizeof(word), "%.*s", length, rest);
        int word_width = look_text_width(type, word);
        bool is_dash = strcmp(word, "-") == 0, adds_hyphen = false;
        if (x > 0 && (is_dash || x + space + word_width > width || strlen(lines[line]) + 1 + length > LABEL_LINE_CHARS)) {
            line++;             // The second part of a name begins in a new line, without its dash.
            x = 0;
            rest += is_dash ? length + strspn(rest + length, " ") : 0;
            continue;
        }
        if (word_width > width) {
            used = break_word(type, width, word, &adds_hyphen);
            if (used == 0) {
                break;
            }
        }
        size_t at = strlen(lines[line]);
        snprintf(lines[line] + at, sizeof(lines[0]) - at, "%s%.*s%s", x > 0 ? " " : "", used, word, adds_hyphen ? "-" : "");
        x += (x > 0 ? space : 0) + (used < length ? width : word_width);
        letters += count_letters(word, used);
        rest += used + strspn(rest + used, " ");
    }
    if (*rest && letters < 4) {
        return;         // "The" says nothing.
    }
    int count = 0;
    while (count < most && lines[count][0]) {
        count++;
    }
    // Without the number at the end of its title, it would be the name of the first game.
    const char *end_of_title = strstr(rest, " - ");
    char number[8] = "";
    end_of_title = end_of_title ? end_of_title : text + strlen(text);
    int digits = 0;
    while (end_of_title - digits > text && digits < (int)sizeof(number) - 1 && end_of_title[-digits - 1] != ' ') {
        digits++;
    }
    snprintf(number, sizeof(number), "%.*s", digits, end_of_title - digits);
    if (*rest && count > 0 && number[0] && strspn(number, "0123456789") + strspn(number, "IVX") == strlen(number)) {
        char *last = lines[count - 1], *end = last + strlen(last);
        while (end > last && look_text_width(type, last) + look_text_width(type, number) + space > width) {
            while (end > last && *--end != ' ');
            *end = '\0';
        }
        snprintf(end, sizeof(lines[0]) - (end - last), "%s%s", end > last ? " " : "", number);
    }
    int y = (area.y0 + area.y1 - (count * line_height)) / 2;
    for (int i = 0; i < count; i++) {
        look_text(type, color, area.x0 - 2, y + (line_height * 13 / 16) + (i * line_height), width + 4, lines[i]);
    }
}

int look_text_width (const type_t *type, const char *text) {
    // The color makes no difference, but it is likely to be drawn in this one.
    const entry_t_ *it = text[0] ? get(type, get_ink(type->color, 0, 0), LINE_MAX, 0, text, false) : NULL;
    return it ? it->width : 0;
}
