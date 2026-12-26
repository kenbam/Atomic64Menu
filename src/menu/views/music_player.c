#include "../menu_bgm.h"
#include "../mp3_player.h"
#include "../look.h"
#include "../sound.h"
#include "../fonts.h"
#include "../ui_components/constants.h"
#include "views.h"

#include <stdio.h>
#include <string.h>


#define SEEK_SECONDS        (5)
#define SEEK_SECONDS_FAST   (60)

#define LEVEL_STEP          (8)
#define LEVELS              (SEEKBAR_WIDTH / LEVEL_STEP)
#define LEVEL_HEIGHT        (80)        // Above and below the middle
#define LEVEL_Y             (212)
#define TIME_Y              (330)


static char *convert_error_message (mp3player_err_t err) {
    switch (err) {
        case MP3PLAYER_ERR_OUT_OF_MEM: return "There isn't enough memory to play this song.";
        case MP3PLAYER_ERR_INVALID_FILE: return "This song can't be played.\n\nIt may be damaged, a WAV64 above 48 kHz,\nor made by another version of audioconv64.";
        default: return "This song can't be read.\n\nCopy it to the SD card again.";
    }
}

static char song_name[256];
static float levels[LEVELS];        // Of the last moments, the newest one first
static uint32_t level_ticks;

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

/** The sound of the last two seconds, moving to the left. */
static void draw_levels (void) {
    color_t color = look_is_active() ? ui_components_get_progress_color() : PROGRESSBAR_DONE_COLOR;
    for (int i = 0; i < LEVELS; i++) {
        int height = 2 + (int)(levels[i] * LEVEL_HEIGHT);
        height = height > LEVEL_HEIGHT ? LEVEL_HEIGHT : height;
        int x = SEEKBAR_X + SEEKBAR_WIDTH - ((i + 1) * LEVEL_STEP);
        canvas_fill(x, LEVEL_Y - height, x + LEVEL_STEP - 3, LEVEL_Y + height, color);
    }
}


static void process (menu_t *menu) {
    mp3player_err_t err;

    err = mp3player_process();
    if (err != MP3PLAYER_OK) {
        menu_show_error(menu, convert_error_message(err));
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    } else if (menu->actions.enter) {
        err = mp3player_toggle();
        if (err != MP3PLAYER_OK) {
            menu_show_error(menu, convert_error_message(err));
        }
        sound_play_effect(SFX_ENTER);
    } else if (mp3player_can_seek() && (menu->actions.go_left || menu->actions.go_right)) {
        int seconds = menu->actions.go_fast ? SEEK_SECONDS_FAST : SEEK_SECONDS;
        err = mp3player_seek(menu->actions.go_left ? (-seconds) : seconds);
        if (err != MP3PLAYER_OK) {
            menu_show_error(menu, convert_error_message(err));
        }
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    ui_components_layout_draw();

    if (!look_draw_music(song_name, mp3player_get_progress(), mp3player_is_playing())) {
        if (look_is_active()) {
            ui_components_title_draw(song_name);
        } else {
            ui_components_main_text_draw(STL_YELLOW, ALIGN_CENTER, VALIGN_TOP, "%s", song_name);
        }
        draw_levels();
    }
    ui_components_seekbar_draw(mp3player_get_progress());

    float duration = mp3player_get_duration();
    char played[16];
    char total[16];
    format_time(played, sizeof(played), duration * mp3player_get_progress());
    format_time(total, sizeof(total), duration);
    // TIME_Y is the baseline.
    canvas_text(&(rdpq_textparms_t) { .width = SEEKBAR_WIDTH, .align = ALIGN_LEFT }, SEEKBAR_X, TIME_Y, played, strlen(played));
    canvas_text(&(rdpq_textparms_t) { .width = SEEKBAR_WIDTH, .align = ALIGN_RIGHT }, SEEKBAR_X, TIME_Y, total, strlen(total));

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "A: %s\n"
        "B: Back\n",
        mp3player_is_playing() ? "Pause" : mp3player_is_finished() ? "Play again" : "Play"
    );

    if (mp3player_can_seek()) {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT,
            ALIGN_RIGHT, VALIGN_TOP,
            "◀ ▶: Rewind and forward"
        );
    }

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
        menu_show_error(menu, convert_error_message(err));
        mp3player_deinit();
        return;
    }

    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);

    err = mp3player_load(path_get(path));
    if (err != MP3PLAYER_OK) {
        menu_show_error(menu, convert_error_message(err));
        mp3player_deinit();
    } else {
        snprintf(song_name, sizeof(song_name), "%s", menu->browser.entry->name);
        char *extension = strrchr(song_name, '.');
        if (extension && extension != song_name) {
            *extension = '\0';
        }
        memset(levels, 0, sizeof(levels));
        sound_bgm_meter_enable(true);

        err = mp3player_play();
        if (err != MP3PLAYER_OK) {
            menu_show_error(menu, convert_error_message(err));
            mp3player_deinit();
        }
    }

    path_free(path);
}

void view_music_player_display (menu_t *menu, surface_t *display) {
    process(menu);
    update_levels();

    draw(menu, display);

    if (menu->next_mode != MENU_MODE_MUSIC_PLAYER) {
        deinit(menu);
    }
}
