#include "host.h"
#include "menu/settings.h"

static void free_strings (settings_t *settings) {
    free(settings->default_directory);
    free(settings->bgm_file);
    free(settings->screensaver_logo_file);
}

static uint64_t now_us;
uint64_t get_ticks_us (void) { return now_us; }

int main (void) {
    settings_t settings = {0};
    settings_init("config.ini");

    // First boot creates the file with defaults.
    settings_load(&settings);
    CHECK(settings.first_run && settings.screensaver_wait_seconds == 30);
    char *text = read_file("config.ini");
    CHECK(text && strstr(text, "screensaver_wait_seconds=30\n"));
    free(text);

    // 5 minutes doesn't fit in 8 bits. Loading twice doesn't leak the strings.
    settings.first_run = false;
    settings.screensaver_wait_seconds = 300;
    settings_save(&settings);
    settings_load(&settings);
    CHECK(settings.screensaver_wait_seconds == 300);

    // Several changes in a row are saved once, a second after the last or when asked.
    char *before = read_file("config.ini");
    settings.screensaver_wait_seconds = 60;
    settings_save_soon();
    now_us += 900000;
    settings_poll(&settings, false);
    settings.screensaver_wait_seconds = 300;
    settings.soundfx_enabled = !settings.soundfx_enabled;
    settings_save_soon();
    now_us += 900000;
    settings_poll(&settings, false);
    CHECK(file_is("config.ini", before));
    now_us += 200000;
    settings_poll(&settings, false);
    char *after = read_file("config.ini");
    CHECK(strcmp(before, after) != 0);
    settings.soundfx_enabled = !settings.soundfx_enabled;
    settings_save_soon();
    settings_poll(&settings, true);
    CHECK(file_is("config.ini", before));
    remove("config.ini");
    settings_poll(&settings, true);
    CHECK(!file_exists("config.ini"));
    write_file("config.ini", before);
    free(before);
    free(after);

    // Power lost during the swap: the leftover is used, not replaced with defaults.
    CHECK(rename("config.ini", "config.ini.tmp") == 0);
    settings_load(&settings);
    CHECK(!settings.first_run && settings.screensaver_wait_seconds == 300);

    settings_reset_to_defaults();
    settings_load(&settings);
    CHECK(settings.first_run);

    // A file that can't be read is not replaced with defaults.
    break_file("config.ini");
    settings_load(&settings);
    CHECK(settings.first_run);
    settings_save(&settings);
    CHECK(file_is_broken("config.ini"));

    free_strings(&settings);
    return 0;
}
