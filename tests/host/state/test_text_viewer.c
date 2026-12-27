#include "host.h"
#include "libdragon.h"
#include "utils/memory.h"

/* libdragon stops the console if there is no memory for a layout. Here that fails the test. */
#define LOOK_H__
#define FONTS_H__
#define SOUND_H__
#define VIEWS_H__
enum { FNT_DEFAULT = 1 };
enum { STL_DEFAULT, STL_GRAY };
enum { ALIGN_LEFT };
enum { VALIGN_TOP };
enum { WRAP_WORD };
enum { SFX_EXIT };
typedef enum { MENU_MODE_TEXT_VIEWER, MENU_MODE_BROWSER, MENU_MODE_ERROR } menu_mode_t;
#define TEXT_LINE_SPACING_ADJUST    (0)
#define LINE_HEIGHT                 (18)
#define CHARS_IN_LINE               (60)
typedef struct { int style_id, width, height, align, valign, wrap, line_spacing; } rdpq_textparms_t;
typedef struct { uint8_t bytes[8]; } rdpq_paragraph_char_t;
typedef struct { float advance_y; int nchars, capacity; rdpq_paragraph_char_t chars[]; } rdpq_paragraph_t;
typedef const char path_t;
typedef struct { const char *path, *name; } entry_t;
typedef struct {
    struct { entry_t *entry; const char *directory; } browser;
    struct { bool back, go_up, go_down, go_fast; } actions;
    menu_mode_t next_mode;
} menu_t;

/* Memory with a limit */
static size_t used, limit;
bool memory_is_free (size_t bytes) { return used + bytes <= limit; }
static void *resize (void *old, size_t bytes) {
    size_t *block = old ? (size_t *)old - 2 : NULL;
    if (!memory_is_free(bytes)) {       // The old piece stays until its content is in the new one
        return NULL;
    }
    size_t before = block ? *block : 0;
    block = realloc(block, bytes + 16);
    *block = bytes;
    used += bytes - before;
    return block + 2;
}
static void *clear (size_t bytes) {
    void *block = resize(NULL, bytes);
    return block ? memset(block, 0, bytes) : NULL;
}
static void give_back (void *old) {
    if (old) {
        used -= ((size_t *)old)[-2];
        free((size_t *)old - 2);
    }
}

static rdpq_paragraph_t *built;
static int line_chars;
static void grow (int capacity) {
    built = resize(built, sizeof(*built) + (capacity + 1) * sizeof(built->chars[0]));
    CHECK(built);
    built->capacity = capacity;
}
static void rdpq_paragraph_builder_begin (const rdpq_textparms_t *parms, int font, rdpq_paragraph_t *layout) {
    built = NULL;
    grow(256);
    built->nchars = line_chars = 0;
    built->advance_y = LINE_HEIGHT;
}
static void rdpq_paragraph_builder_style (int style) { }
static void rdpq_paragraph_builder_newline (void) {
    built->advance_y += LINE_HEIGHT;
    line_chars = 0;
}
static void rdpq_paragraph_builder_span (const char *text, int length) {
    for (int i = 0; i < length; i++) {
        if (built->nchars == built->capacity) grow(built->capacity * 2);
        built->nchars++;
        if (++line_chars > CHARS_IN_LINE) rdpq_paragraph_builder_newline();
    }
}
static rdpq_paragraph_t *rdpq_paragraph_builder_end (void) { return built; }
static void rdpq_paragraph_free (rdpq_paragraph_t *paragraph) { give_back(paragraph); }

static char message[128];
static void menu_show_error (menu_t *menu, const char *text) {
    snprintf(message, sizeof(message), "%s", text);
    menu->next_mode = MENU_MODE_ERROR;
}
static path_t *path_create (const char *path) { return path; }
static path_t *path_clone_push (const char *directory, const char *name) { return name; }
static const char *path_get (path_t *path) { return path; }
static void path_free (path_t *path) { }
static int look_page_style (int style) { return style; }
static void sound_play_effect (int effect) { }
static void sound_poll_if_low (void) { }
static void canvas_begin (surface_t *display) { }
static void canvas_show (void) { }
static void canvas_set_clip (int x0, int y0, int x1, int y1) { }
static void canvas_reset_clip (void) { }
static int drawn;
static void canvas_paragraph (rdpq_paragraph_t *paragraph, int x, int y, bool shadow) { drawn += paragraph->nchars; }
static void ui_components_background_draw (void) { }
static void ui_components_layout_draw (void) { }
static void ui_components_list_scrollbar_draw (int position, int items, int visible) { }
#define ui_components_actions_bar_text_draw(...) ((void)0)

#define malloc(bytes)       resize(NULL, bytes)
#define realloc             resize
#define calloc(count, size) clear((count) * (size))
#define free                give_back
#include "menu/views/text_viewer.c"
#undef free

static void write_text (int bytes) {
    static char data[KiB(128) + 1];
    for (int i = 0; i < bytes; i++) data[i] = i % 71 == 70 ? '\n' : 'a' + i % 26;
    data[bytes] = '\0';
    write_file("long.txt", data);
}

/** Returns whether it is shown. If not, the menu has a message and all of its memory back. */
static bool opens (int bytes, size_t memory) {
    entry_t entry = { .path = "long.txt" };
    menu_t menu = { .browser.entry = &entry };
    write_text(bytes);
    limit = memory;
    used = drawn = 0;
    message[0] = '\0';
    view_text_viewer_init(&menu);
    if (menu.next_mode == MENU_MODE_ERROR) {
        CHECK(!text && used == 0 && strstr(message, "not enough memory"));
        return false;
    }
    CHECK(text && message[0] == '\0');
    // To the end of the text and back to the list
    menu.actions.go_down = menu.actions.go_fast = true;
    for (int i = 0; i < text->lines; i++) view_text_viewer_display(&menu, NULL);
    CHECK(drawn > 0 && text->offset == text->max_offset);
    menu.actions.back = true;
    view_text_viewer_display(&menu, NULL);
    CHECK(menu.next_mode == MENU_MODE_BROWSER && !text && used == 0);
    return true;
}

int main (void) {
    // As much as the list of games leaves with 4 MB, and what a long text needs
    CHECK(opens(KiB(2), KiB(128)));
    CHECK(!opens(KiB(20), KiB(128)));
    CHECK(opens(KiB(20), KiB(300)));
    CHECK(!opens(KiB(40), KiB(300)));
    CHECK(opens(KiB(128), KiB(2048)));
    for (size_t memory = KiB(60); memory < KiB(600); memory += 1000) opens(KiB(40), memory);
    return 0;
}
