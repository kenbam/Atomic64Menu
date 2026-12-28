#include "host.h"
#include <libdragon.h>
#include "menu/settings.h"

static void free_strings (settings_t *settings) {
    free(settings->default_directory);
    free(settings->bgm_file);
    free(settings->background_file);
    free(settings->screensaver_logo_file);
}

static uint64_t now_us;
uint64_t get_ticks_us (void) { return now_us; }

static reset_type_t reset_type = RESET_WARM;
reset_type_t sys_reset_type (void) { return reset_type; }

int main (void) {
    settings_t settings = {0};
    settings_init("config.ini");

    // First boot creates the file with defaults.
    settings_load(&settings);
    CHECK(settings.first_run && settings.screensaver_wait_seconds == 30 && settings.start_on == START_ON_DISCOVER && settings.look == 2);
    char *text = read_file("config.ini");
    CHECK(text && strstr(text, "screensaver_wait_seconds=30\n"));
    free(text);

    // The settings of a menu from before the looks
    FILE *older = fopen("config.ini", "w");
    fputs("[menu]\nui_theme=3\n", older);
    fclose(older);
    settings_load(&settings);
    CHECK(settings.look == 0 && settings.ui_theme == 3);

    // 5 minutes doesn't fit in 8 bits. Loading twice doesn't leak the strings.
    settings.first_run = false;
    settings_set_string(&settings.bgm_file, "Song.mp3");
    settings.screensaver_wait_seconds = 300;
    settings_save(&settings);
    settings_load(&settings);
    CHECK(settings.screensaver_wait_seconds == 300 && strcmp(settings.bgm_file, "Song.mp3") == 0);

    // The number of players stays after a reset, and not after the power was off.
    settings.tonight_players = 3;
    settings_save(&settings);
    settings_load(&settings);
    CHECK(settings.tonight_players == 3);
    reset_type = RESET_COLD;
    settings_load(&settings);
    CHECK(settings.tonight_players == 0);
    settings_poll(&settings, false, true);
    reset_type = RESET_WARM;
    settings_load(&settings);
    CHECK(settings.tonight_players == 0);

    // Several changes in a row are saved once, a second after the last or when asked.
    char *before = read_file("config.ini");
    settings.screensaver_wait_seconds = 60;
    settings_save_soon();
    now_us += 900000;
    settings_poll(&settings, false, false);
    settings.screensaver_wait_seconds = 300;
    settings.soundfx_enabled = !settings.soundfx_enabled;
    settings_save_soon();
    now_us += 900000;
    settings_poll(&settings, false, false);
    CHECK(file_is("config.ini", before));
    now_us += 200000;
    settings_poll(&settings, true, false);
    now_us += 900000;
    settings_poll(&settings, false, false);
    CHECK(file_is("config.ini", before));
    now_us += 200000;
    settings_poll(&settings, false, false);
    char *after = read_file("config.ini");
    // Someone who never stops pressing buttons
    settings.screensaver_wait_seconds = 90;
    settings_save_soon();
    for (int i = 0; i < 49; i++) {
        now_us += 100000;
        settings_poll(&settings, true, false);
    }
    CHECK(file_is("config.ini", after));
    now_us += 200000;
    settings_poll(&settings, true, false);
    CHECK(!file_is("config.ini", after));
    settings.screensaver_wait_seconds = 300;
    settings_save(&settings);
    CHECK(file_is("config.ini", after));
    CHECK(strcmp(before, after) != 0);
    settings.soundfx_enabled = !settings.soundfx_enabled;
    settings_save_soon();
    settings_poll(&settings, false, true);
    CHECK(file_is("config.ini", before));
    remove("config.ini");
    settings_poll(&settings, false, true);
    CHECK(!file_exists("config.ini"));
    write_file("config.ini", before);
    free(before);
    free(after);

    // A save that fails once is tried again.
    char *old = read_file("config.ini");
    settings.soundfx_enabled = !settings.soundfx_enabled;
    fill_card("config.ini");
    settings_save(&settings);
    CHECK(file_is("config.ini", old));
    now_us += 1000000;
    settings_poll(&settings, false, false);
    CHECK(file_is("config.ini", old));
    now_us += 2500000;
    settings_poll(&settings, false, false);
    CHECK(!file_is("config.ini", old) && !settings_take_failure());
    // After three times the player is told, once.
    settings.soundfx_enabled = !settings.soundfx_enabled;
    settings_save_soon();
    for (int i = 0; i < 10; i++) {
        fill_card("config.ini");
        now_us += 6000000;
        settings_poll(&settings, false, false);
        CHECK(settings_take_failure() == (i == 2));
    }
    remove("config.ini.tmp");
    settings_poll(&settings, false, false);
    CHECK(!file_is("config.ini", old));
    fill_card("config.ini");
    settings_save(&settings);
    CHECK(!file_is("config.ini", old));
    settings_save_again(&settings);         // As a game starts
    CHECK(file_is("config.ini", old));
    write_file("config.ini", "x");
    settings_save_again(&settings);
    CHECK(file_is("config.ini", "x"));
    settings_save(&settings);
    CHECK(file_is("config.ini", old));
    free(old);

    // A file from before the margins became one switch, with a style that is gone.
    char *current = read_file("config.ini");
    write_file("config.ini", "[menu]\nscreensaver_style=5\nscreensaver_smooth_mode=true\nscreensaver_margin_left=2\nscreensaver_wait_seconds=90\n");
    settings_load(&settings);
    CHECK(settings.screensaver_style == SCREENSAVER_STYLE_PIPES && !settings.screensaver_crt_border);
    CHECK(settings.screensaver_wait_seconds == 90);
    // Nothing changes by itself for somebody who used the menu before.
    CHECK(settings.start_on == START_ON_LAST_TAB && settings.last_tab == 0);
    settings_save(&settings);
    char *rewritten = read_file("config.ini");
    CHECK(!strstr(rewritten, "screensaver_margin") && !strstr(rewritten, "smooth_mode"));
    free(rewritten);
    write_file("config.ini", current);
    free(current);
    settings_load(&settings);

    // Power lost during the swap: the leftover is used, not replaced with defaults.
    CHECK(rename("config.ini", "config.ini.tmp") == 0);
    settings_load(&settings);
    CHECK(!settings.first_run && settings.screensaver_wait_seconds == 300);

    // The defaults count at once, and a later save doesn't bring the old values back.
    settings.use_saves_folder = false;
    settings.game_boy_emulator = 1;
    settings_reset(&settings);
    CHECK(!settings.use_saves_folder && settings.game_boy_emulator == 1);
    CHECK(settings.screensaver_wait_seconds == 30 && strcmp(settings.default_directory, "/") == 0);
    settings_save(&settings);
    settings_load(&settings);
    CHECK(settings.screensaver_wait_seconds == 30 && !settings.first_run);

    // A file that can't be read is not replaced with defaults.
    break_file("config.ini");
    settings_load(&settings);
    CHECK(settings.first_run);
    settings_save(&settings);
    CHECK(file_is_broken("config.ini"));

    free_strings(&settings);
    return 0;
}
