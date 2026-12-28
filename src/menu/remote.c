/**
 * @file remote.c
 * @brief Control of the menu over USB for tests on a console, built only with FEATURE_PERF_TRACE
 * @ingroup menu
 */

#ifdef FEATURE_PERF_TRACE

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>
#include <usb.h>

#include "canvas.h"
#include "flashcart/sector_cache.h"
#include "pad.h"
#include "remote.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/utils.h"
#include "utils/text_scan.h"

#define STEPS_MAX       (256)
#define NAME_LENGTH     (24)
#define PARTS_MAX       (24)
#define VIEWS_MAX       (6)
#define SETTLE_FRAMES   (60)            // After a picture, until the music has caught up
#define STOP_MARK       (0x103FFFF8)
#define STOPPED         (0x53544F50)    // STOP
#define RCP_MHZ         (RCP_FREQUENCY / 1000000)


typedef struct {
    char kind;                  // p, w, m, d, s, l, o, e, g (start) or n (song)
    joypad_buttons_t buttons;
    int frames;                 // press: how long the buttons are down
    int pause;                  // press: how long to wait then
    char name[NAME_LENGTH];
    char *path;                 // open, start: the game, song: the file
} step_t;

static step_t steps[STEPS_MAX];
static int first = 0;
static int count = 0;
static int frame = 0;           // Of the first step
static uint32_t frame_start = 0;
static joypad_buttons_t down;
static uint16_t ignored;            // Until they are released
static joypad_buttons_t pressed;
static char *page_to_open = NULL;
static char *song_to_play = NULL;
static const char *last_view = "";
static char *game_of_page = NULL;   // Without the "sd:"
static char song[256];             // Loaded since the last mark
static const char *button_of_page = NULL;
static bool is_untouched = false;   // No button since open
static bool failed = false;         // The menu is not where the script wants it, so no step may follow

/** Of the real controllers, since the last mark */
static struct {
    uint16_t buttons;           // All that were down
    uint32_t first_ms;
    int stick_x, stick_y;       // The furthest from the center
} pads[JOYPAD_PORT_COUNT];

/** What happened since the last mark. */
static struct {
    char name[NAME_LENGTH];
    uint32_t start_ms;
    uint32_t last_frame;
    int frames;
    int late;                   // Took longer than one field
    uint32_t longest_us;
    uint32_t cpu_us;            // All work of the CPU, with waiting for the RSP and the card
    uint32_t drawing_us;        // The RDP had something to do
    uint32_t pipe_us;           // The RDP was drawing, and not waiting for commands or memory
    struct {
        const char *name;
        uint32_t us;
    } parts[PARTS_MAX];         // All frames together
    struct {
        const char *name;
        int frames;
    } views[VIEWS_MAX];
} segment = { .name = "boot" };

/** Time since the last frame started. */
static struct {
    const char *name;
    uint32_t us;
} parts[PARTS_MAX];
static int part_count = 0;
static uint32_t part_start = 0;

/** Lines to send at the next mark. Sending one takes some milliseconds, which would make frames late. */
static char notes[16 * 1024];
static int notes_length = 0;
static uint32_t printed_underruns = 0;    // Also those between two segments belong to one

static joypad_buttons_t parse_buttons (const char *text) {
    joypad_buttons_t buttons = {0};
    char name[8];
    int length;
    while (text_scan(text, "%7[A-Z]%n", name, &length) == 1) {
        if (!strcmp(name, "A")) buttons.a = 1;
        if (!strcmp(name, "B")) buttons.b = 1;
        if (!strcmp(name, "Z")) buttons.z = 1;
        if (!strcmp(name, "START")) buttons.start = 1;
        if (!strcmp(name, "U")) buttons.d_up = 1;
        if (!strcmp(name, "D")) buttons.d_down = 1;
        if (!strcmp(name, "L")) buttons.d_left = 1;
        if (!strcmp(name, "R")) buttons.d_right = 1;
        if (!strcmp(name, "LT")) buttons.l = 1;
        if (!strcmp(name, "RT")) buttons.r = 1;
        if (!strcmp(name, "CU")) buttons.c_up = 1;
        if (!strcmp(name, "CD")) buttons.c_down = 1;
        if (!strcmp(name, "CL")) buttons.c_left = 1;
        if (!strcmp(name, "CR")) buttons.c_right = 1;
        text += length;
        if (*text != '+') {
            break;
        }
        text++;
    }
    return buttons;
}

void remote_add_step (const char *line) {
    if (failed) {
        debugf("REMOTE done\n");
        return;
    }
    char kind[8];
    char value[NAME_LENGTH] = "";
    step_t step = { .frames = 3, .pause = 5 };
    if (count == STEPS_MAX || text_scan(line, "%7s %23s %d %d", kind, value, &step.frames, &step.pause) < 1) {
        debugf("REMOTE ignored: %s\n", line);
        return;
    }
    step.kind = kind[0];
    if (step.kind == 'p') {
        step.buttons = parse_buttons(value);
    } else if (step.kind == 'w') {
        step.frames = 0;
        step.pause = atoi(value);
    }
    strcpy(step.name, value);
    if (step.kind == 'o') {
        step.path = strdup(line + strlen("open "));
    } else if (strncmp(line, "start ", strlen("start ")) == 0) {
        step.kind = 'g';
        step.path = strdup(line + strlen("start "));
        step.frames = 3;
        step.pause = 300;
    } else if (strncmp(line, "song ", strlen("song ")) == 0) {
        step.kind = 'n';
        step.path = strdup(line + strlen("song "));
    }
    steps[(first + count++) % STEPS_MAX] = step;
}

/** A picture or the lines of a segment stop the menu for up to half a second. The buffer holds more than that, but only when it is full. */
static void fill_music (void) {
    for (int i = 0; i < 64; i++) {
        sound_poll();
    }
}

static void send_picture (const char *name) {
    fill_music();
    rspq_wait();
    // The register itself is one line further in every other field, because the picture is interlaced.
    uint32_t address = vi_read(VI_ORIGIN) & 0x00FFFFFF;
    uint32_t header[4] = { DATATYPE_SCREENSHOT, 2, display_get_width(), display_get_height() };
    debugf("SHOT %s\n", name);
    usb_write(DATATYPE_HEADER, header, sizeof(header));
    usb_write(DATATYPE_SCREENSHOT, (void *)(0xA0000000 | address), header[1] * header[2] * header[3]);
    // usb_write stops waiting after 100 ms, and drops all that comes while the picture is still on its way.
    for (int i = 0; i < 50; i++) {
        wait_ms(20);
        debugf("SHOT sent\n");
        if (!usb_timedout()) {
            break;
        }
    }
    // Sending takes a while, which is not the fault of the menu.
    segment.last_frame = TICKS_READ();
}

/** The mean time of each step, without what happens while the next frame has to wait. */
static void print_steps (int frames) {
    char text[256];
    int length = 0;
    for (int i = 0; i < PARTS_MAX && segment.parts[i].name && length < (int)sizeof(text); i++) {
        int us = segment.parts[i].us / frames;
        if (us >= 50) {
            length += snprintf(text + length, sizeof(text) - length, " %s=%.2f", segment.parts[i].name, us / 1000.0f);
        }
    }
    if (length > 0) {
        debugf("STEPS%s\n", text);
    }
}

/** What the real controllers did, without what was down from the start. A script can't know what they opened. */
static void note_pads (void) {
    JOYPAD_PORT_FOREACH (port) {
        joypad_buttons_t buttons = pad_get_buttons(port);
        joypad_inputs_t inputs = joypad_get_inputs(port);
        if (buttons.raw && !pads[port].buttons) {
            pads[port].first_ms = get_ticks_ms();
        }
        pads[port].buttons |= buttons.raw;
        is_untouched = is_untouched && buttons.raw == 0;
        if (!pad_is_direction_ignored(port)) {
            pads[port].stick_x = MAX(pads[port].stick_x, abs(inputs.stick_x));
            pads[port].stick_y = MAX(pads[port].stick_y, abs(inputs.stick_y));
        }
    }
}

static void print_pads (void) {
    JOYPAD_PORT_FOREACH (port) {
        if (joypad_is_connected(port) || pads[port].buttons) {
            debugf("PAD %d buttons %04x at %lu ms, stick %d %d\n", port + 1, pads[port].buttons,
                (unsigned long)pads[port].first_ms, pads[port].stick_x, pads[port].stick_y);
        }
    }
    memset(pads, 0, sizeof(pads));
}

static void print_segment (void) {
    // The 32-bit counter only lasts 91 seconds.
    uint32_t ms = get_ticks_ms() - segment.start_ms;
    fill_music();
    int frames = segment.frames ? segment.frames : 1;
    char views[160] = "";
    for (int i = 0, length = 0; i < VIEWS_MAX && segment.views[i].name && length < (int)sizeof(views); i++) {
        length += snprintf(views + length, sizeof(views) - length, " %s:%d", segment.views[i].name, segment.views[i].frames);
    }
    debugf("SEG %-16s fps=%.1f frames=%d late=%d max=%.1fms cpu=%.1fms rdp=%.1fms pipe=%.1fms underruns=%lu views%s\n", segment.name,
        segment.frames * 1000.0f / ms, segment.frames, segment.late, segment.longest_us / 1000.0f, segment.cpu_us / 1000.0f / frames,
        segment.drawing_us / 1000.0f / frames, segment.pipe_us / 1000.0f / frames,
        (unsigned long)(sound_get_underruns() - printed_underruns), views);
    printed_underruns = sound_get_underruns();
    print_steps(frames);
    print_pads();
    if (song[0]) {
        debugf("SONG %s\n", song);
        song[0] = '\0';
    }
    for (char *line = strtok(notes, "\n"); line; line = strtok(NULL, "\n")) {
        debugf("%s\n", line);
    }
    notes[0] = '\0';
    notes_length = 0;
}

/** Returns false if there is no room. */
static bool add_note (const char *text) {
    int length = strlen(text);
    if (notes_length + length >= (int)sizeof(notes)) {
        return false;
    }
    strcpy(notes + notes_length, text);
    notes_length += length;
    return true;
}

void remote_note (const char *format, ...) {
    char text[320];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (count == 0 || !add_note(text)) {
        debugf("%s", text);
    }
}

void remote_song (const char *path, int hz, int channels) {
    snprintf(song, sizeof(song), "%s, %d Hz, %d channels", path, hz, channels);
}

static void start_segment (const char *name) {
    uint32_t now = TICKS_READ();
    notes_length = 0;
    memset(&segment, 0, sizeof(segment));
    segment.start_ms = get_ticks_ms();
    segment.last_frame = frame_start = now;
    strcpy(segment.name, name);
}

void remote_fail (const char *reason) {
    debugf("NOT VALID %s, the menu is in %s\n", reason, last_view);
    failed = true;
    while (count > 0) {
        free(steps[first].path);
        first = (first + 1) % STEPS_MAX;
        count--;
    }
    frame = 0;
    down.raw = 0;
    debugf("REMOTE done\n");
}

void remote_page_opened (const char *path) {
    free(game_of_page);
    game_of_page = strdup(strip_fs_prefix((char *)path));
    button_of_page = NULL;
    remote_note("PAGE %s\n", game_of_page);
}

void remote_page_button (const char *text) {
    button_of_page = text;
}

/** Only the page that "open" opened, because a button could have opened a menu or chosen something else on it. */
static bool can_start (const char *path) {
    return is_untouched && game_of_page && strcmp(game_of_page, path) == 0
        && (strcmp(last_view, "LOAD_ROM") == 0 || strcmp(last_view, "LOAD_EMULATOR") == 0);
}

char *remote_take_page (void) {
    char *path = page_to_open;
    page_to_open = NULL;
    return path;
}

char *remote_take_song (void) {
    char *path = song_to_play;
    song_to_play = NULL;
    return path;
}

void remote_in_view (const char *name) {
    last_view = name;
    int i = 0;
    while (i < VIEWS_MAX && segment.views[i].name && segment.views[i].name != name) {
        i++;
    }
    if (i < VIEWS_MAX) {
        segment.views[i].name = name;
        segment.views[i].frames++;
    }
}

void remote_end_frame (void) {
    if (frame_start) {
        segment.cpu_us += TICKS_TO_US(TICKS_SINCE(frame_start));
        frame_start = 0;
    }
}

static void add_to_segment (const char *name, uint32_t us) {
    for (int i = 0; i < PARTS_MAX; i++) {
        if (!segment.parts[i].name || segment.parts[i].name == name) {
            segment.parts[i].name = name;
            segment.parts[i].us += us;
            return;
        }
    }
}

void remote_end_step (const char *name) {
    uint32_t now = TICKS_READ();
    if (frame_start) {
        add_to_segment(name, TICKS_TO_US(now - part_start));
    }
    int i = 0;
    while (i < part_count && parts[i].name != name) {
        i++;
    }
    if (i < PARTS_MAX) {
        if (i == part_count) {
            parts[part_count++].us = 0;
        }
        parts[i].name = name;
        parts[i].us += TICKS_TO_US(now - part_start);
    }
    part_start = now;
}

static void note_long_frame (uint32_t us, uint32_t rdp_us) {
    char text[256];
    int length = 0;
    for (int i = 0; i < part_count && length < (int)sizeof(text); i++) {
        if (parts[i].us >= 500) {
            length += snprintf(text + length, sizeof(text) - length, " %s=%.1f", parts[i].name, parts[i].us / 1000.0f);
        }
    }
    if (length > 0) {
        char line[sizeof(text) + 96];
        snprintf(line, sizeof(line), "LONG %.1fms:%s | rdp %.1fms | card %d reads %.1fms, longest %.1fms\n", us / 1000.0f, text, rdp_us / 1000.0f,
            sector_cache_times.commands, sector_cache_times.us / 1000.0f, sector_cache_times.longest_us / 1000.0f);
        add_note(line);
    }
}

void remote_update (void) {
    note_pads();
    // The counters run at the speed of the RCP and are 24 bits wide.
    uint32_t rdp_us = (*DP_BUSY & 0xFFFFFF) / RCP_MHZ;
    segment.drawing_us += rdp_us;
    segment.pipe_us += (*DP_PIPE_BUSY & 0xFFFFFF) / RCP_MHZ;
    *DP_STATUS = DP_WSTATUS_RESET_PIPE_COUNTER | DP_WSTATUS_RESET_CMD_COUNTER;
    frame_start = TICKS_READ();

    if (segment.last_frame) {
        uint32_t us = TICKS_TO_US(TICKS_SINCE(segment.last_frame));
        segment.longest_us = us > segment.longest_us ? us : segment.longest_us;
        bool is_late = us > (get_tv_type() == TV_PAL ? 25000 : 21000);
        segment.late += is_late;
        if (is_late) {
            note_long_frame(us, rdp_us);
        }
        segment.frames++;
    }
    segment.last_frame = TICKS_READ();
    part_count = 0;
    memset(&sector_cache_times, 0, sizeof(sector_cache_times));
    part_start = segment.last_frame;

    joypad_buttons_t before = down;
    down.raw = 0;
    while (count > 0) {
        step_t *step = &steps[first];
        if (step->kind == 'm') {
            // The picture shows where the last segment ended and this one starts.
            if (frame == 0) {
                print_segment();
                send_picture(step->name);
            }
            if (frame++ < SETTLE_FRAMES) {
                break;
            }
            start_segment(step->name);
        } else if (step->kind == 'd') {
            canvas_draws_everything = strcmp(step->name, "all") == 0;
        } else if (step->kind == 's') {
            send_picture(step->name);
        } else if (step->kind == 'e') {
            if (strcmp(step->name, last_view) != 0) {
                send_picture("unexpected");
                remote_fail(step->name);
                break;
            }
        } else if (step->kind == 'n') {
            free(song_to_play);
            song_to_play = step->path;
            step->path = NULL;
        } else if (step->kind == 'o') {
            if (frame++ == 0) {
                page_to_open = step->path;
                step->path = NULL;
                is_untouched = true;
                free(game_of_page);
                game_of_page = NULL;
                break;
            }
        } else if (step->kind == 'g' && frame == 0 && !can_start(step->path)) {
            send_picture("unexpected");
            remote_fail("start: this is not the page of the game as open left it");
            break;
        } else if (step->kind == 'g' && frame == 0) {
            debugf(button_of_page ? "START %s [%s]\n" : "START %s\n", step->path, button_of_page);
            free(step->path);
            step->path = NULL;
            step->buttons.a = 1;
            down.raw = step->buttons.raw;
            frame++;
            break;
        } else if (step->kind == 'l') {
            debugf("CARD %s\n", sector_cache_is_read_only() ? "locked" : "open");
        } else if (frame < step->frames + step->pause) {
            down.raw = frame < step->frames ? step->buttons.raw : 0;
            is_untouched = is_untouched && down.raw == 0;
            frame++;
            break;
        }
        frame = 0;
        first = (first + 1) % STEPS_MAX;
        if (--count == 0) {
            print_pads();
            debugf("TOTAL underruns=%lu\n", (unsigned long)sound_get_underruns());
            debugf("REMOTE done\n");
        }
    }
    pressed.raw = down.raw & ~before.raw;
    ignored &= down.raw;
}

void remote_stop_before_game (void) {
    if (sector_cache_is_read_only()) {
        // Text doesn't arrive any more when a game is loaded. tools/console reads this instead.
        io_write(STOP_MARK, STOPPED);
        while (true) {}
    }
}

joypad_buttons_t remote_get_buttons (joypad_port_t port) {
    joypad_buttons_t buttons = pad_get_buttons(port);
    buttons.raw |= port == JOYPAD_PORT_1 ? down.raw & ~ignored : 0;
    return buttons;
}

joypad_buttons_t remote_get_buttons_pressed (joypad_port_t port) {
    joypad_buttons_t buttons = pad_get_buttons_pressed(port);
    buttons.raw |= port == JOYPAD_PORT_1 ? pressed.raw : 0;
    return buttons;
}

joypad_8way_t remote_get_direction (joypad_port_t port, joypad_2d_t axes) {
    if (port == JOYPAD_PORT_1) {
        joypad_buttons_t held = { .raw = down.raw & ~ignored };
        bool c = axes == JOYPAD_2D_C;
        if (c ? held.c_up : held.d_up) return JOYPAD_8WAY_UP;
        if (c ? held.c_down : held.d_down) return JOYPAD_8WAY_DOWN;
        if (c ? held.c_left : held.d_left) return JOYPAD_8WAY_LEFT;
        if (c ? held.c_right : held.d_right) return JOYPAD_8WAY_RIGHT;
    }
    return pad_get_direction(port, axes);
}

void remote_ignore_held (void) {
    pad_ignore_held();
    ignored = down.raw;
}

#endif
