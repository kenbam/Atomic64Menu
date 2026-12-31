// The panel in a game: what it draws in each kind of picture, and that it only touches what it puts back.
// test_panel_screen OUT_DIR [PICTURE.ppm] writes a picture of each state, over a picture of a game.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "boot/boot_io.h"

// In place of resident/hardware.h
#define SUSPEND_HARDWARE_H__
#include "suspend/resident/layout.h"
#define PHYSICAL_ADDRESS(address)   _Generic((address), uint32_t *: PIECE_ADDRESS, default: (uint32_t) (uintptr_t) (address) & 0x1FFFFFFF)
#define cpu_io_read                 read_word
#define cpu_io_write                write_word
#define cpu_io_write_16             write_half

#define MEMORY_SIZE                 (0x00800000)
#define CART_START                  (0x12BE0000)
#define CART_SIZE                   (SAVE_CART_ADDRESS - CART_START)

static uint8_t memory[MEMORY_SIZE], game[MEMORY_SIZE], cart[CART_SIZE];
static uint32_t vi[14];
// Where piece in screen.c is for the test
#define PIECE_ADDRESS               (0x01000000)
#define PIECE_SIZE                  (64)
static uint8_t piece_copy[PIECE_SIZE];
static uint32_t kept_start, kept_end;
static int writes;

static uint32_t get_word (const uint8_t *bytes) { return ((uint32_t) (bytes[0]) << 24) | (bytes[1] << 16) | (bytes[2] << 8) | bytes[3]; }

static uint32_t read_word (io32_t *pointer) {
    uint32_t address = PHYSICAL_ADDRESS(pointer);
    assert(address % 4 == 0);
    if (address >= VI_BASE && address < VI_BASE + sizeof(vi)) {
        return vi[(address - VI_BASE) / 4];
    }
    if (address >= CART_START) {
        assert(address < SAVE_CART_ADDRESS);
        return get_word(cart + address - CART_START);
    }
    if (address >= PIECE_ADDRESS) {
        return get_word(piece_copy + address - PIECE_ADDRESS);
    }
    assert(address < MEMORY_SIZE);
    return get_word(memory + address);
}

static void write_bytes (uint32_t address, uint32_t value, int size) {
    address = PHYSICAL_ADDRESS(address);
    assert(address % size == 0 && address >= kept_start && address + size <= kept_end);
    for (int i = 0; i < size; i++) {
        memory[address + i] = value >> (8 * (size - 1 - i));
    }
    writes++;
}

static void write_word (io32_t *pointer, uint32_t value) { write_bytes(PHYSICAL_ADDRESS(pointer), value, 4); }
static void write_half (uint32_t address, uint16_t value) { write_bytes(address, value, 2); }

bool cart_store (uint32_t address, uint32_t cart_address, size_t size) {
    assert(address % 8 == 0 && size % 8 == 0 && address + size <= PHYSICAL_ADDRESS(PANEL_ADDRESS));
    assert(cart_address >= CART_START && cart_address + size <= LETTERS_CART_ADDRESS);
    memcpy(cart + cart_address - CART_START, memory + address, size);
    kept_start = address;
    kept_end = address + size;
    return true;
}

bool cart_load (uint32_t address, uint32_t cart_address, size_t size) {
    if (size == PIECE_SIZE) {
        memcpy(piece_copy, cart + cart_address - CART_START, size);
        return true;
    }
    assert(address == kept_start && address + size == kept_end);
    memcpy(memory + address, cart + cart_address - CART_START, size);
    return true;
}

#include "suspend/resident/screen.c"

static bool is_saving, has_card = true;
static int leaves, arms, frame;
static const char *presses;         // U, D, A and B, and - for a frame without one
static const char *quick = "";      // The same, while it draws
static bool draws = true;
static void look_at_frame (char press);

static void wait_ms (uint32_t ms) { draws = false; }
typedef struct { int nothing; } clock_state_t;
static clock_state_t clock_stop (void) { return (clock_state_t) { 0 }; }
static void clock_go_on (const clock_state_t *clock) {}

bool cart_set_writable (bool writable) { return true; }
bool cart_has_sd_card (void) { return has_card; }
bool cart_is_saving (void) { return is_saving; }
bool cart_select_menu (void) { leaves++; return false; }
#include "suspend/resident/config.h"
static suspend_config_t settings;
#define config settings

// In place of resident/sound_queue.h
#define SUSPEND_SOUND_QUEUE_H__
typedef struct { int nothing; } sound_queue_t;
static sound_queue_t sound_queue_get (void) { return (sound_queue_t) { 0 }; }
static void sound_queue_put_back (const sound_queue_t *queue, uint32_t search_end) {}

#include "suspend/resident/panel.c"

void arm (uint32_t mode, uint32_t tries) { arms++; }
void menu_start (uint32_t tv_type) { abort(); }
void controller_wait_for_release (void) {}

uint32_t controller_read (void) {
    char press = '-';
    if (!draws) {
        look_at_frame(*presses);
        press = *presses++;
    } else if ((frame > 0) && *quick) {
        press = *quick++;
    }
    draws = true;
    if (press == 'S') {
        is_saving = true;
        return 0;
    }
    return press == 'U' ? BUTTON_UP : press == 'D' ? BUTTON_DOWN : press == 'A' ? BUTTON_A : press == 'B' ? BUTTON_B : 0;
}

static const uint32_t letter_words[] = {
#define LETTER_WORDS(...) __VA_ARGS__,
#undef LARGE_LETTERS
#undef SMALL_LETTERS
#undef TINY_LETTERS
#include "suspend/resident/letters.h"
};
_Static_assert(sizeof(letter_words) <= LETTERS_MAX_SIZE, "letters");

static int width, height, line_width, pixel_size;
static uint32_t origin;
static const char *out;
static char name[100];
static uint8_t *backdrop;
static int backdrop_width, backdrop_height;

static void set_picture (int new_width, int new_height, int new_line_width, int size, uint32_t start) {
    width = new_width, height = new_height, line_width = new_line_width, pixel_size = size, origin = start;
    memset(vi, 0, sizeof(vi));
    vi[0] = size == 2 ? 2 : 3;
    vi[1] = 0x80000000 | start;
    vi[2] = line_width;
    vi[9] = (100 << 16) | (100 + 640);      // As VI->H_LIMITS and so on
    vi[10] = (30 << 16) | (30 + 480);
    vi[12] = (1024 * width + 639) / 640;
    vi[13] = (1024 * height + 239) / 240;
    for (uint32_t i = 0; i < MEMORY_SIZE; i++) {
        memory[i] = i * 7 + i / 1000;
    }
    for (int y = 0; y < height && backdrop; y++) {
        for (int x = 0; x < width; x++) {
            const uint8_t *from = backdrop + (y * backdrop_height / height * backdrop_width + x * backdrop_width / width) * 3;
            uint8_t *to = memory + start + (y * line_width + x) * size;
            if (size == 4) {
                memcpy(to, from, 3);
            } else {
                int color = (from[0] >> 3 << 11) | (from[1] >> 3 << 6) | (from[2] >> 3 << 1) | 1;
                to[0] = color >> 8;
                to[1] = color;
            }
        }
    }
    memcpy(game, memory, MEMORY_SIZE);
}

static void write_picture (const char *state) {
    if (!out) {
        return;
    }
    char path[300];
    snprintf(path, sizeof(path), "%s/%s-%s.ppm", out, name, state);
    FILE *f = fopen(path, "wb");
    assert(f);
    fprintf(f, "P6 %d %d 255\n", width, height);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            uint32_t color = read_pixel(origin + (y * line_width + x) * pixel_size);
            fputc(color >> 24, f);
            fputc(color >> 16, f);
            fputc(color >> 8, f);
        }
    }
    fclose(f);
}

static uint8_t first_picture[MEMORY_SIZE];
static int frame;

static void look_at_frame (char press) {
    char state[20];
    snprintf(state, sizeof(state), "%02d", frame);
    write_picture(state);
    if (frame++ == 0) {
        memcpy(first_picture, memory, MEMORY_SIZE);
    } else if (press == 'B') {
        // All that was drawn again looks as it did first
        assert(memcmp(memory, first_picture, MEMORY_SIZE) == 0);
    }
}

static void run_panel (const char *title, const char *new_presses) {
    snprintf(name, sizeof(name), "%s", title);
    frame = writes = 0;
    is_saving = false;
    presses = new_presses;
    pressed = 0;
    memset(screen_text, 0, sizeof(screen_text));
    panel_main();
    is_saving = false;
    assert(memcmp(memory, game, MEMORY_SIZE) == 0);
}

static bool opens (void) {
    writes = 0;
    bool opened = screen_open(false, 0);
    assert(writes == 0);
    return opened;
}

int main (int count, char **arguments) {
    if (count > 1) {
        out = arguments[1];
    }
    if (count > 2) {
        FILE *f = fopen(arguments[2], "rb");
        assert(f && fscanf(f, "P6 %d %d 255", &backdrop_width, &backdrop_height) == 2);
        fgetc(f);
        backdrop = malloc(backdrop_width * backdrop_height * 3);
        assert(fread(backdrop, backdrop_width * 3, backdrop_height, f) == (size_t) (backdrop_height));
        fclose(f);
    }
    for (size_t i = 0; i < sizeof(letter_words); i++) {
        cart[LETTERS_CART_ADDRESS - CART_START + i] = letter_words[i / 4] >> (24 - i % 4 * 8);
    }

    static const struct { const char *name; int width, height, line_width, size; uint32_t start; } pictures[] = {
        { "320x240x16", 320, 240, 320, 2, 0x100000 }, { "320x240x32", 320, 240, 320, 4, 0x200000 }, { "640x480x32", 640, 480, 640, 4, 0x300000 },
        { "640x240x16", 640, 240, 640, 2, 0x100000 }, { "640x480x16", 640, 480, 640, 2, 0x100002 }, { "200x120x16", 200, 120, 200, 2, 0x100002 },
        { "168x96x32", 168, 96, 200, 4, 0x100004 },
    };
    for (size_t i = 0; i < sizeof(pictures) / sizeof(pictures[0]); i++) {
        set_picture(pictures[i].width, pictures[i].height, pictures[i].line_width, pictures[i].size, pictures[i].start);
        settings = (suspend_config_t) { .can_suspend = SUSPEND_EXPERIMENTAL };
        run_panel(pictures[i].name, "-D----------D----------U----------U----------B");
        assert(writes > 0);
    }

    set_picture(320, 240, 320, 2, 0x100000);
    settings = (suspend_config_t) { .can_suspend = SUSPEND_TESTED, .has_place = true };
    run_panel("tested", "-D-----------A");
    assert(arms == 1);
    settings = (suspend_config_t) { .can_suspend = SUSPEND_NOT };
    run_panel("no-suspend", "-UD-----------A-U-----------A");
    assert(leaves == 1);
    settings = (suspend_config_t) { .is_emulator = true };
    run_panel("emulator", "-D-----------SA-U-----------A");
    has_card = false;
    run_panel("card-out", "-D-----------A-U-----------A");
    has_card = true;
    assert(leaves == 1 && arms == 1);
    // To the last row and into it, while the light still moves
    settings = (suspend_config_t) { .can_suspend = SUSPEND_EXPERIMENTAL };
    quick = "-D-A";
    run_panel("quick", "-D-----------UU-U-----------B");
    assert(leaves == 2 && arms == 1);

    // What state.c shows
    static const char *messages[][3] = {
        { "Suspending", "Keep the power on." }, { "Not suspended", "The game was too busy.", "Try again in a moment." },
        { "Not suspended", "It couldn't be stored.", "Try again in a moment." },
        { "Can't go on", "Your place is still in", "the options of the game." }, { "Going on", "from where you suspended." },
    };
    for (size_t i = 0; i < sizeof(messages) / sizeof(messages[0]); i++) {
        memset(screen_text, 0, sizeof(screen_text));
        assert(screen_open(i == 0, SCREEN_ROWS - 1));
        memcpy(screen_text + SCREEN_ROWS - 1, messages[i], sizeof(messages[i]));
        screen_draw();
        snprintf(name, sizeof(name), "message-%d", (int) (i));
        write_picture("0");
        memcpy(first_picture, memory, MEMORY_SIZE);
        screen_draw();
        assert(memcmp(memory, first_picture, MEMORY_SIZE) == 0);
        screen_close();
        assert(memcmp(memory, game, MEMORY_SIZE) == 0);
    }

    // No picture, one that ends in the memory of the panel, one that is too small, an odd address, and too much to keep
    assert(opens());
    vi[0] = 0;
    assert(!opens());
    set_picture(320, 240, 320, 2, 0x100000);
    vi[1] = PHYSICAL_ADDRESS(PANEL_ADDRESS) - 320 * 2 * 100;
    assert(!opens());
    vi[1] = 0x100001;
    assert(!opens());
    set_picture(160, 240, 320, 2, 0x100000);
    assert(!opens());
    set_picture(320, 80, 320, 2, 0x100000);
    assert(!opens());
    set_picture(640, 480, 1024, 4, 0x100000);
    assert(opens() && screen.layout == &layouts[1]);
    set_picture(640, 480, 1100, 4, 0x100000);
    assert(!opens());
    free(backdrop);
    return 0;
}
