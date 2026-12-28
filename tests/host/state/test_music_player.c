#include <strings.h>

#include "host.h"
#include "libdragon.h"

/* The player with a list of files, without sound and screen */
#define MENU_BGM_H__
#define LOOK_H__
#define READ_AHEAD_H__
#define SOUND_H__
#define FONTS_H__
#define COMPONENTS_CONSTANTS_H__
#define VIEWS_H__
#define SECTOR_CACHE_H__
#define MENU_SCREENSAVER_H__
#define UI_COMPONENTS_H__
#define UI_CLOCK_H__
#define UI_CLOCK_RATE   (30)
#define DISPLAY_WIDTH   (640)
#define RGBA32(r, g, b, a) (0)
#include "menu/mp3_player.h"
typedef uint32_t color_t;
typedef struct { int x0, y0, x1, y1; } area_t;
enum { STL_DEFAULT, STL_GRAY, STL_YELLOW };
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
enum { VALIGN_TOP };
enum { SFX_EXIT, SFX_ENTER, SFX_CURSOR, SFX_SETTING };
enum { SEEKBAR_X = 60, SEEKBAR_WIDTH = 520, PROGRESSBAR_DONE_COLOR = 0 };
typedef enum { MENU_MODE_MUSIC_PLAYER, MENU_MODE_BROWSER, MENU_MODE_ERROR } menu_mode_t;
typedef enum {
    UI_BACKGROUND_VISUALIZER_BARS, UI_BACKGROUND_VISUALIZER_PULSE_WASH, UI_BACKGROUND_VISUALIZER_SUNBURST, UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE,
} ui_background_visualizer_style_t;
typedef enum { ENTRY_TYPE_DIR, ENTRY_TYPE_MUSIC, ENTRY_TYPE_OTHER } entry_type_t;
typedef struct { int width, align; } rdpq_textparms_t;
typedef struct { float peak_l, peak_r; } sound_bgm_meter_t;
typedef char path_t;
typedef struct { char *name; entry_type_t type; } entry_t;
typedef struct {
    struct { entry_t *entry, *list; int entries, selected; path_t *directory; } browser;
    struct { bool back, enter, go_up, go_down, go_left, go_right, go_fast, repeated, options, look; } actions;
    struct { bool background_visualizer_enabled, bgm_enabled; char *bgm_file; } settings;
    bool bgm_reload_requested;
    menu_mode_t next_mode;
} menu_t;
#define TICKS_SINCE(ticks)      (0)
#define TICKS_FROM_MS(ms)       (1)

static char message[128];
static void menu_show_error (menu_t *menu, const char *text) {
    snprintf(message, sizeof(message), "%s", text);
    menu->next_mode = MENU_MODE_ERROR;
}
static path_t *path_clone_push (const char *directory, const char *name) { return strdup(name); }
static char *path_get (path_t *path) { return path; }
static void path_free (path_t *path) { free(path); }

/* The song. A name with "broken" can't be opened, one with "cut" ends with an error. */
static char loaded[64];
static bool is_playing, is_finished, card_is_dead, no_memory;
static int loads;
static int plays;
mp3player_err_t mp3player_init (void) { return MP3PLAYER_OK; }
void mp3player_deinit (void) { loaded[0] = '\0'; is_playing = false; }
void mp3player_unload (void) { mp3player_deinit(); }
mp3player_err_t mp3player_load (char *path) {
    loads++;
    if (card_is_dead) {
        mp3player_deinit();
        return MP3PLAYER_ERR_IO;
    }
    if (strstr(path, "broken")) {
        if (!strstr(path, "wav64")) mp3player_deinit();     // Otherwise the last song stays
        return MP3PLAYER_ERR_INVALID_FILE;
    }
    snprintf(loaded, sizeof(loaded), "%s", path);
    is_playing = is_finished = false;
    return MP3PLAYER_OK;
}
const char *mp3player_get_path (void) { return loaded[0] ? loaded : NULL; }
mp3player_err_t mp3player_process (void) {
    if (loaded[0] && is_finished && strstr(loaded, "cut")) {
        mp3player_deinit();
        return MP3PLAYER_ERR_IO;
    }
    is_playing = is_playing && !is_finished;
    return MP3PLAYER_OK;
}
bool mp3player_is_playing (void) { return is_playing; }
bool mp3player_is_finished (void) { return loaded[0] && is_finished; }
mp3player_err_t mp3player_play (void) {
    if (!loaded[0]) return MP3PLAYER_ERR_NO_FILE;
    if (no_memory) return MP3PLAYER_ERR_OUT_OF_MEM;
    is_playing = true;
    is_finished = false;
    plays++;
    return MP3PLAYER_OK;
}
mp3player_err_t mp3player_toggle (void) {
    if (!is_playing) return mp3player_play();
    is_playing = false;
    return MP3PLAYER_OK;
}
bool mp3player_can_seek (void) { return loaded[0] && !strstr(loaded, "wav64"); }
mp3player_err_t mp3player_seek (int seconds) { is_finished = seconds > 5; return MP3PLAYER_OK; }
float mp3player_get_duration (void) { return 60; }
float mp3player_get_progress (void) { return 0; }
char *mp3player_error_text (mp3player_err_t err) { return err == MP3PLAYER_ERR_IO ? "read" : "broken"; }
static bool sector_cache_card_is_dead (void) { return card_is_dead; }
static bool read_ahead_directory (const char *path) {
    static int frames;
    return ++frames % 3 == 0;
}

static uint32_t clock_ticks;
static uint32_t ui_clock_ticks (void) { return clock_ticks++; }
static int saves, awake, drawn_style, names_shown;
static void settings_save_soon (void) { saves++; }
static void settings_set_string (char **setting, const char *value) {
    free(*setting);
    *setting = strdup(value);
}
static void screensaver_keep_awake (void) { awake++; }
static void ui_components_visualizer_draw (ui_background_visualizer_style_t style) { drawn_style = style; }
static void canvas_line (int style, int align, int x, int y, int width, const char *text, const char *note) { names_shown++; }

static char hints[2][128];
#define ui_components_actions_bar_text_draw(style, align, valign, ...) snprintf(hints[align == ALIGN_RIGHT], sizeof(hints[0]), __VA_ARGS__)
static void menu_bgm_deinit (void) { }
static void sound_play_effect (int effect) { }
static void sound_bgm_meter_enable (bool on) { }
static void sound_bgm_meter_get (sound_bgm_meter_t *meter) { }
static bool look_is_active (void) { return false; }
static bool look_draw_music (const char *name, float progress, bool playing) { return true; }
static color_t ui_components_get_progress_color (void) { return 0; }
static void canvas_begin (surface_t *display) { }
static void canvas_show (void) { }
static void canvas_fill (int x0, int y0, int x1, int y1, color_t color) { }
static void canvas_custom (area_t area, void (*draw) (const void *, const area_t *), const void *data, size_t size) { draw(data, &area); }
static void rdpq_set_mode_fill (color_t color) { }
static void rdpq_fill_rectangle (int x0, int y0, int x1, int y1) { CHECK(x0 < x1 && y0 < y1); }
static void canvas_text (const rdpq_textparms_t *parms, int x, int y, const char *text, int length) { }
static void ui_components_background_draw (void) { }
static void ui_components_layout_draw (void) { }
static void ui_components_seekbar_draw (float progress) { }
static void ui_components_title_draw (const char *text) { }
#define ui_components_main_text_draw(...) ((void)0)

#include "menu/views/music_player.c"

static entry_t list[320];
static menu_t menu;

static void open_list (int start, const char *names[]) {
    int count = 0;
    for (; names[count]; count++) {
        const char *extension = strrchr(names[count], '.');
        bool is_song = extension && (!strcmp(extension, ".mp3") || !strcmp(extension, ".wav64"));
        list[count] = (entry_t) { (char *)names[count], !extension ? ENTRY_TYPE_DIR : is_song ? ENTRY_TYPE_MUSIC : ENTRY_TYPE_OTHER };
    }
    menu = (menu_t) { .browser = { &list[start], list, count, start, "/menu/music" } };
    message[0] = '\0';
    card_is_dead = is_finished = false;
    view_music_player_init(&menu);
}

static void show (int frames) {
    for (int i = 0; i < frames; i++) {
        view_music_player_display(&menu, NULL);
        memset(&menu.actions, 0, sizeof(menu.actions));
    }
}

static void end_song (void) {
    is_finished = true;
    show(20);
}

#define PRESS(button) (menu.actions.button = true, show(1))

static bool plays_song (const char *name) {
    return strcmp(loaded, name) == 0 && is_playing && menu.next_mode == MENU_MODE_MUSIC_PLAYER
        && strcmp(menu.browser.entry->name, name) == 0 && menu.browser.entry == &list[menu.browser.selected];
}

static void test_order (void) {
    open_list(1, (const char *[]) { "folder", "a.mp3", "notes.txt", "b.mp3", "c.wav64", NULL });
    CHECK(plays_song("a.mp3") && strcmp(song.name, "a") == 0 && song.number == 1 && song.count == 3);
    PRESS(go_up);
    CHECK(plays_song("a.mp3") && plays == 1);        // Nothing before it, and it doesn't start again
    PRESS(go_down);
    CHECK(plays_song("b.mp3"));
    menu.actions.repeated = true;
    PRESS(go_down);
    CHECK(plays_song("b.mp3"));
    end_song();
    CHECK(plays_song("c.wav64"));
    end_song();
    CHECK(!is_playing && song.was_last && strstr(hints[0], "Play again"));
    PRESS(enter);
    CHECK(plays_song("c.wav64") && strstr(hints[0], "Pause"));
    PRESS(go_up);
    CHECK(plays_song("b.mp3"));
    PRESS(back);
    CHECK(menu.next_mode == MENU_MODE_BROWSER && !loaded[0] && menu.browser.selected == 3);
}

/* It goes on in the screensaver too, where only the poll runs */
static void test_screensaver (void) {
    open_list(0, (const char *[]) { "a.mp3", "b.mp3", NULL });
    is_finished = true;
    for (int i = 0; i < 5; i++) view_music_player_poll(&menu);
    CHECK(plays_song("b.mp3"));
}

static void test_broken (void) {
    const char *names[] = { "a.mp3", "b broken.mp3", "c broken.wav64", "d cut.wav64", "e.mp3", "f broken.mp3", NULL };
    open_list(0, names);
    end_song();
    CHECK(plays_song("d cut.wav64"));                // Reached by itself, so its error is skipped too
    end_song();
    CHECK(plays_song("e.mp3") && !message[0]);
    end_song();
    CHECK(!is_playing && song.was_last && strcmp(loaded, "e.mp3") == 0 && !message[0]);
    CHECK(menu.browser.selected == 4);
    PRESS(enter);
    CHECK(plays_song("e.mp3"));

    // Chosen ones tell what is wrong, and the list is on them
    PRESS(go_down);
    CHECK(menu.next_mode == MENU_MODE_ERROR && strcmp(message, "broken") == 0 && menu.browser.selected == 5);
    open_list(1, names);
    CHECK(menu.next_mode == MENU_MODE_ERROR && !loaded[0]);
    open_list(3, names);
    end_song();
    CHECK(menu.next_mode == MENU_MODE_ERROR && strcmp(message, "read") == 0);

    // Without the card it doesn't try hundreds of files
    open_list(0, names);
    card_is_dead = true;
    end_song();
    CHECK(menu.next_mode == MENU_MODE_ERROR && strcmp(message, "read") == 0);
}

static void test_no_memory (void) {
    open_list(0, (const char *[]) { "a.mp3", "b.mp3", "c.mp3", "d.mp3", NULL });
    no_memory = true;
    loads = 0;
    end_song();
    show(40);
    CHECK(strcmp(loaded, "a.mp3") == 0 && strcmp(song.name, "a") == 0 && !is_playing && !message[0]);
    CHECK(menu.browser.selected == 0 && loads == 2);     // The next one, and this one again
    show(2 * RETRY_TICKS);
    CHECK(strcmp(loaded, "a.mp3") == 0 && loads > 2 && loads <= 8);
    no_memory = false;
    show(2 * RETRY_TICKS);
    CHECK(plays_song("b.mp3"));                         // None was left out

    // The buttons work while it waits
    no_memory = true;
    end_song();
    show(10);
    PRESS(options);
    CHECK(strcmp(menu.settings.bgm_file, "b.mp3") == 0);
    free(menu.settings.bgm_file);
    menu.settings.bgm_file = NULL;
    saves = 0;
    no_memory = false;
    PRESS(enter);
    CHECK(plays_song("b.mp3"));
    show(2 * RETRY_TICKS);
    CHECK(plays_song("b.mp3"));

    // One that the player chose tells it
    no_memory = true;
    PRESS(go_down);
    CHECK(menu.next_mode == MENU_MODE_ERROR && !loaded[0]);
    no_memory = false;
}

static void test_pairs (void) {
    const char *names[] = { "a.mp3", "a.wav64", "ab.mp3", "c.mp3", "C.wav64", NULL };
    open_list(0, names);
    PRESS(go_down);
    CHECK(plays_song("ab.mp3"));
    PRESS(go_up);
    CHECK(plays_song("a.wav64"));
    PRESS(go_up);
    CHECK(plays_song("a.wav64"));
    CHECK(song.number == 1 && song.count == 3);
    open_list(3, names);
    CHECK(song.number == 3);
    end_song();
    CHECK(!is_playing && song.was_last);
    // An old WAV64 is broken, but not the MP3 next to it
    open_list(0, (const char *[]) { "a.mp3", "x broken.wav64", "x broken.mp3", NULL });
    end_song();
    CHECK(song.was_last && song.tried == -1);
}

static void test_pause (void) {
    open_list(0, (const char *[]) { "a.mp3", "b.mp3", NULL });
    PRESS(enter);
    CHECK(!is_playing);
    menu.actions.go_fast = true;
    PRESS(go_right);                            // To the end, while it is on hold
    show(10);
    CHECK(!is_playing && strcmp(loaded, "a.mp3") == 0 && strstr(hints[0], "Play again"));
    PRESS(enter);
    CHECK(plays_song("a.mp3"));
    menu.actions.go_fast = true;
    PRESS(go_right);
    show(10);
    CHECK(plays_song("b.mp3"));
}

static void test_many (void) {
    static char texts[300][24];
    const char *names[301] = { NULL };
    for (int i = 0; i < 300; i++) {
        snprintf(texts[i], sizeof(texts[i]), i == 0 || i == 299 ? "%03d.mp3" : "%03d broken.mp3", i);
        names[i] = texts[i];
    }
    open_list(0, names);
    is_finished = true;
    show(200);
    CHECK(!is_playing && song.tried > 0);
    PRESS(enter);                               // There is nothing to pause
    CHECK(menu.next_mode == MENU_MODE_MUSIC_PLAYER);
    show(900);
    CHECK(plays_song("299.mp3"));
}

static void test_menu_music (void) {
    open_list(0, (const char *[]) { "sd:/menu/music/a.mp3", "sd:/menu/music/b.mp3", NULL });
    CHECK(strcmp(strip_fs_prefix(loaded), "/menu/music/a.mp3") == 0);
    show(1);
    CHECK(strstr(hints[1], "R: Use in menu"));
    PRESS(options);
    CHECK(saves == 1 && menu.settings.bgm_enabled && menu.bgm_reload_requested && strcmp(menu.settings.bgm_file, "/menu/music/a.mp3") == 0);
    CHECK(strstr(hints[1], "In the menu"));
    PRESS(options);
    CHECK(saves == 1);
    PRESS(go_down);
    CHECK(strstr(hints[1], "R: Use in menu"));
    free(menu.settings.bgm_file);
}

static void test_visualizers (void) {
    open_list(0, (const char *[]) { "a.mp3", "b.mp3", NULL });
    static const int order[] = {
        UI_BACKGROUND_VISUALIZER_BARS, UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE, UI_BACKGROUND_VISUALIZER_SUNBURST,
    };
    for (int i = 0; i < 3; i++) {
        PRESS(look);
        CHECK(awake == i + 1 && drawn_style == order[i]);
    }
    PRESS(look);
    CHECK(awake == 3);                          // Off again
    PRESS(look);
    show(200);
    names_shown = 0;
    show(5);
    CHECK(names_shown == 0);
    end_song();                                 // The next one shows its name
    CHECK(plays_song("b.mp3") && names_shown > 0 && drawn_style == UI_BACKGROUND_VISUALIZER_BARS);
    PRESS(options);
    CHECK(!menu.settings.bgm_file);             // No hint says that it does something
    PRESS(back);
    CHECK(plays_song("b.mp3"));
    PRESS(back);
    CHECK(menu.next_mode == MENU_MODE_BROWSER);
}

int main (void) {
    test_order();
    test_screensaver();
    test_broken();
    test_no_memory();
    test_pairs();
    test_pause();
    test_many();
    test_menu_music();
    test_visualizers();
    return 0;
}
