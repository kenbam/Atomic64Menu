#include "../menu_bgm.h"
#include "../mp3_player.h"
#include "../look.h"
#include "../read_ahead.h"
#include "../screensaver.h"
#include "../sound.h"
#include "../fonts.h"
#include "../ui_clock.h"
#include "../ui_components.h"
#include "../ui_components/constants.h"
#include "views.h"
#include "flashcart/sector_cache.h"
#include "utils/fs.h"
#include "utils/utils.h"

#include <stdio.h>
#include <string.h>


#define SEEK_SECONDS        (5)
#define SEEK_SECONDS_FAST   (60)

#define LEVEL_STEP          (8)
#define LEVELS              (SEEKBAR_WIDTH / LEVEL_STEP)
#define LEVEL_HEIGHT        (80)        // Above and below the middle
#define LEVEL_Y             (212)
#define TIME_Y              (330)
#define NAME_Y              (424)       // Over a visualizer
#define NAME_HEIGHT         (28)

#define NAME_TICKS          (3 * UI_CLOCK_RATE)
#define RETRY_TICKS         (3 * UI_CLOCK_RATE)     // Without memory for the next song

static const ui_background_visualizer_style_t visualizers[] = {
    UI_BACKGROUND_VISUALIZER_BARS, UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE, UI_BACKGROUND_VISUALIZER_SUNBURST,
};
#define VISUALIZERS         ((int)(sizeof(visualizers) / sizeof(visualizers[0])))


static struct {
    char name[256];
    int index;              // In the list of the file browser
    int number, count;      // Among the songs of the folder
    int tried;              // After a song that ended, the file that was tried last. -1 for none
    uint32_t retry_at;      // The same, 0 for now
    bool was_chosen;        // By the player, so that a problem with it is told
    bool is_paused;
    bool was_last;          // It ended, and nothing comes after it
} song;
static float levels[LEVELS];        // Of the last moments, the newest one first
static uint32_t level_ticks;
static int visualizer;             // From 1, 0 for none
static uint32_t name_shown_at;

static void format_time (char *buffer, size_t buffer_length, float seconds) {
    int s = (int)seconds;
    if (s >= 3600) {
        snprintf(buffer, buffer_length, "%d:%02d:%02d", s / 3600, (s % 3600) / 60, s % 60);
    } else {
        snprintf(buffer, buffer_length, "%d:%02d", s / 60, s % 60);
    }
}

static void update_levels (void) {
    if (!mp3player_is_playing() || (uint32_t)TICKS_SINCE(level_ticks) < (uint32_t)TICKS_FROM_MS(33)) {
        return;
    }
    level_ticks = TICKS_READ();
    sound_bgm_meter_t meter = {0};
    sound_bgm_meter_get(&meter);
    memmove(levels + 1, levels, sizeof(levels) - sizeof(levels[0]));
    levels[0] = (meter.peak_l + meter.peak_r) * 0.5f;
}

typedef struct {
    color_t color;
    uint8_t heights[LEVELS];
} level_bars_t;

static void draw_level_bars (const void *data, const area_t *clip) {
    const level_bars_t *bars = data;
    rdpq_set_mode_fill(bars->color);
    for (int i = 0; i < LEVELS; i++) {
        int x = SEEKBAR_X + SEEKBAR_WIDTH - ((i + 1) * LEVEL_STEP);
        int x0 = MAX(x, clip->x0), x1 = MIN(x + LEVEL_STEP - 3, clip->x1);
        int y0 = MAX(LEVEL_Y - bars->heights[i], clip->y0), y1 = MIN(LEVEL_Y + bars->heights[i], clip->y1);
        if (x0 < x1 && y0 < y1) {
            rdpq_fill_rectangle(x0, y0, x1, y1);
        }
    }
}

/** The sound of the last two seconds, moving to the left. All bars at once, because comparing them one by one takes 3 ms. */
static void draw_levels (void) {
    level_bars_t bars = { .color = ui_components_get_progress_color() };
    for (int i = 0; i < LEVELS; i++) {
        int height = 2 + (int)(levels[i] * LEVEL_HEIGHT);
        bars.heights[i] = MIN(height, LEVEL_HEIGHT);
    }
    area_t area = { SEEKBAR_X, LEVEL_Y - LEVEL_HEIGHT, SEEKBAR_X + SEEKBAR_WIDTH, LEVEL_Y + LEVEL_HEIGHT };
    canvas_custom(area, draw_level_bars, &bars, sizeof(bars));
}


/** The MP3 that a WAV64 was made from often sits next to it. */
static bool is_same_song (const char *name, const char *other) {
    const char *extension = strrchr(name, '.');
    size_t length = extension ? (size_t)(extension - name) : strlen(name);
    return strncasecmp(name, other, length) == 0 && strrchr(other, '.') == other + length;
}

/** The next song in the list, or the one before it with a step of -1. Returns -1 if there is none. */
static int find_song (const menu_t *menu, int from, int step) {
    const entry_t *list = menu->browser.list;
    for (int i = from + step; i >= 0 && i < menu->browser.entries; i += step) {
        if (list[i].type == ENTRY_TYPE_MUSIC && !is_same_song(list[i].name, list[song.index].name)) {
            return i;
        }
    }
    return -1;
}

static void count_songs (const menu_t *menu) {
    const entry_t *last = NULL;
    song.count = 0;
    for (int i = 0; i < menu->browser.entries; i++) {
        const entry_t *entry = &menu->browser.list[i];
        if (entry->type == ENTRY_TYPE_MUSIC) {
            song.count += !last || !is_same_song(entry->name, last->name);
            last = entry;
        }
        if (i == song.index) {
            song.number = song.count;
        }
    }
}

static mp3player_err_t load_song (menu_t *menu, int index) {
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.list[index].name);
    mp3player_err_t err = mp3player_load(path_get(path));
    path_free(path);
    return err;
}

static mp3player_err_t play_song (menu_t *menu, int index) {
    mp3player_err_t err = load_song(menu, index);
    if (err == MP3PLAYER_OK && (err = mp3player_play()) != MP3PLAYER_OK) {
        mp3player_unload();     // Or it would be there with the name of the last one
    }
    if (err != MP3PLAYER_OK) {
        return err;
    }
    // The list is on this song when the player goes back
    menu->browser.selected = index;
    menu->browser.entry = &menu->browser.list[index];
    snprintf(song.name, sizeof(song.name), "%s", menu->browser.entry->name);
    char *extension = strrchr(song.name, '.');
    if (extension && extension != song.name) {
        *extension = '\0';
    }
    song.index = index;
    count_songs(menu);
    song.tried = -1;
    song.retry_at = 0;
    song.was_chosen = song.is_paused = song.was_last = false;
    name_shown_at = ui_clock_ticks();
    return MP3PLAYER_OK;
}

static void choose_song (menu_t *menu, int index) {
    menu->browser.selected = index;
    menu->browser.entry = &menu->browser.list[index];
    mp3player_err_t err = play_song(menu, index);
    song.was_chosen = true;
    if (err != MP3PLAYER_OK) {
        menu_show_error(menu, mp3player_error_text(err));
    }
}

/** Goes on with the next song. Files that can't be played are left out, one per frame. */
static void go_on (menu_t *menu) {
    if (song.retry_at && (int32_t)(ui_clock_ticks() - song.retry_at) < 0) {
        return;
    }
    song.retry_at = 0;
    int next = find_song(menu, song.tried, 1);
    if (next < 0) {
        song.tried = -1;
        song.was_last = true;
        // "Play again" needs it, and the files after it closed it.
        mp3player_err_t err = mp3player_get_path() ? MP3PLAYER_OK : load_song(menu, song.index);
        if (err != MP3PLAYER_OK) {
            menu_show_error(menu, mp3player_error_text(err));
        }
        return;
    }
    // What was mixed of the last song is still heard meanwhile.
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.list[next].name);
    bool is_ready = read_ahead_directory(path_get(path));
    path_free(path);
    if (!is_ready) {
        return;
    }
    mp3player_err_t err = play_song(menu, next);
    if (err == MP3PLAYER_ERR_IO && sector_cache_card_is_dead()) {
        menu_show_error(menu, mp3player_error_text(err));
    } else if (err == MP3PLAYER_ERR_OUT_OF_MEM) {
        load_song(menu, song.index);        // The one on the screen
        song.retry_at = ui_clock_ticks() + RETRY_TICKS;
    } else if (err != MP3PLAYER_OK) {
        song.tried = next;
    }
}

void view_music_player_poll (menu_t *menu) {
    mp3player_err_t err = mp3player_process();
    if (err != MP3PLAYER_OK && (song.was_chosen || sector_cache_card_is_dead())) {
        menu_show_error(menu, mp3player_error_text(err));
    } else if (song.tried < 0 && (err != MP3PLAYER_OK || (mp3player_is_finished() && !song.is_paused && !song.was_last))) {
        song.tried = song.index;
    }
    if (song.tried >= 0 && menu->next_mode == MENU_MODE_MUSIC_PLAYER) {
        go_on(menu);
    }
}

/** Whether it is the "Music file" of the settings, and heard in the menu. */
static bool is_menu_music (const menu_t *menu) {
    const char *path = mp3player_get_path(), *file = menu->settings.bgm_file;
    return path && file && menu->settings.bgm_enabled && strcasecmp(strip_fs_prefix((char *)path), file) == 0;
}

static void use_in_menu (menu_t *menu) {
    settings_set_string(&menu->settings.bgm_file, strip_fs_prefix((char *)mp3player_get_path()));
    menu->settings.bgm_enabled = true;
    menu->bgm_reload_requested = true;
    settings_save_soon();
}

static void process (menu_t *menu) {
    mp3player_err_t err;

    view_music_player_poll(menu);
    if (menu->next_mode != MENU_MODE_MUSIC_PLAYER) {
        return;
    }
    int step = menu->actions.repeated || menu->actions.go_left || menu->actions.go_right ? 0
        : menu->actions.go_up ? -1 : menu->actions.go_down ? 1 : 0;
    int chosen = step ? find_song(menu, song.index, step) : -1;
    if (menu->actions.look || (menu->actions.back && visualizer > 0)) {
        sound_play_effect(menu->actions.look ? SFX_SETTING : SFX_EXIT);
        visualizer = menu->actions.look ? (visualizer + 1) % (VISUALIZERS + 1) : 0;
        name_shown_at = ui_clock_ticks();
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    } else if (chosen >= 0) {
        sound_play_effect(SFX_CURSOR);
        choose_song(menu, chosen);
    } else if (song.tried >= 0 && !song.retry_at) {
        return;
    } else if (menu->actions.enter) {
        song.tried = -1;        // It no longer waits for the next one
        song.retry_at = 0;
        err = mp3player_toggle();
        song.is_paused = !mp3player_is_playing();
        song.was_last = false;
        if (err != MP3PLAYER_OK) {
            menu_show_error(menu, mp3player_error_text(err));
        }
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.options && visualizer == 0 && mp3player_get_path() && !is_menu_music(menu)) {
        use_in_menu(menu);
        sound_play_effect(SFX_SETTING);
    } else if (mp3player_can_seek() && (menu->actions.go_left || menu->actions.go_right)) {
        int seconds = menu->actions.go_fast ? SEEK_SECONDS_FAST : SEEK_SECONDS;
        err = mp3player_seek(menu->actions.go_left ? (-seconds) : seconds);
        song.was_last = false;
        if (err != MP3PLAYER_OK) {
            menu_show_error(menu, mp3player_error_text(err));
        }
    }
}

/** There are no hints, so that nothing stays on the screen. */
static void draw_visualizer (surface_t *display) {
    canvas_begin(display);
    ui_components_visualizer_draw(visualizers[visualizer - 1]);
    if (ui_clock_ticks() - name_shown_at < NAME_TICKS) {
        canvas_fill(0, NAME_Y, DISPLAY_WIDTH, NAME_Y + NAME_HEIGHT, RGBA32(0, 0, 0, 0xFF));
        canvas_line(STL_DEFAULT, ALIGN_CENTER, SEEKBAR_X, NAME_Y + 4, SEEKBAR_WIDTH, song.name, NULL);
    }
    canvas_show();
}

static void draw (menu_t *menu, surface_t *d) {
    float progress = song.was_last ? 1.0f : mp3player_get_progress();

    canvas_begin(d);

    ui_components_background_draw();

    ui_components_layout_draw();

    if (!look_draw_music(song.name, progress, mp3player_is_playing())) {
        if (look_is_active()) {
            ui_components_title_draw(song.name);
        } else {
            ui_components_main_text_draw(STL_YELLOW, ALIGN_CENTER, VALIGN_TOP, "%s", song.name);
        }
        draw_levels();
    }
    ui_components_seekbar_draw(progress);

    float duration = mp3player_get_duration();
    char played[16];
    char total[16];
    format_time(played, sizeof(played), duration * progress);
    format_time(total, sizeof(total), duration);
    // TIME_Y is the baseline.
    canvas_text(&(rdpq_textparms_t) { .width = SEEKBAR_WIDTH, .align = ALIGN_LEFT }, SEEKBAR_X, TIME_Y, played, strlen(played));
    canvas_text(&(rdpq_textparms_t) { .width = SEEKBAR_WIDTH, .align = ALIGN_RIGHT }, SEEKBAR_X, TIME_Y, total, strlen(total));

    if (song.count > 1) {
        char place[24];
        snprintf(place, sizeof(place), "%d/%d", song.number, song.count);
        canvas_text(&(rdpq_textparms_t) { .width = SEEKBAR_WIDTH, .align = ALIGN_CENTER }, SEEKBAR_X, TIME_Y, place, strlen(place));
    }

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "A: %s%s\n"
        "B: Back",
        mp3player_is_playing() ? "Pause" : mp3player_is_finished() || song.was_last ? "Play again" : "Play",
        song.count > 1 ? " | ▲ ▼: Song" : ""
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "Z: Visualizer\n%s", is_menu_music(menu) ? "In the menu" : "R: Use in menu"
    );

    canvas_show();
}

static void deinit (menu_t *menu) {
    sound_bgm_meter_enable(menu->settings.background_visualizer_enabled);
    mp3player_deinit();
}


void view_music_player_init (menu_t *menu) {
    mp3player_err_t err;

    // The background music uses the same player.
    menu_bgm_deinit();

    err = mp3player_init();
    if (err != MP3PLAYER_OK) {
        menu_show_error(menu, mp3player_error_text(err));
        mp3player_deinit();
        return;
    }

    choose_song(menu, menu->browser.selected);
    if (menu->next_mode != MENU_MODE_MUSIC_PLAYER) {
        mp3player_deinit();
        return;
    }
    memset(levels, 0, sizeof(levels));
    visualizer = 0;
    sound_bgm_meter_enable(true);
}

void view_music_player_display (menu_t *menu, surface_t *display) {
    process(menu);
    update_levels();

    if (visualizer > 0) {
        screensaver_keep_awake();
        draw_visualizer(display);
    } else {
        draw(menu, display);
    }

    if (menu->next_mode != MENU_MODE_MUSIC_PLAYER) {
        deinit(menu);
    }
}
