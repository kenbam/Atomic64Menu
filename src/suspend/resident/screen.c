/**
 * @file screen.c
 * @brief Draws the panel over the picture of the game
 * @ingroup suspend
 */

#include "cart.h"
#include "hardware.h"
#include "letters.h"
#include "screen.h"
#include "state_format.h"

#define MEMORY_END              (0x00800000)

#define VI_TYPE_MASK            (0x3)
#define VI_POSITION_MASK        (0x3FF)
#define VI_SCALE_MASK           (0xFFF)
#define VI_SCALE_SHIFT          (10)

// Pictures with more pixels than this get a panel of twice the size
#define LARGE_WIDTH             (500)
#define LARGE_HEIGHT            (400)

// Sizes and places are in pixels of a picture with 320x240 pixels, and in halves of them where it says so
#define HALVES                  (2)
#define ROUND                   (8 * HALVES)    // The corners, see get_depth()

// How much of a color is in a mix
#define FULL                    (32)
#define SMOKE                   (26)

#define PIECE_SIZE              (64)

#define NO_LIGHT                (-1000)

#define COLOR_SMOKE             (0x080C10FF)
#define COLOR_WHITE             (0xFFFFFFFF)
#define COLOR_GRAY              (0xD0D0D8FF)
#define COLOR_DARK              (0x080810FF)
#define COLOR_ACCENT            (0x98D078FF)
#define COLOR_EDGE              (0x507048FF)

/** One size of the letters. A letter is step times lines halves, with 4 bits for each. */
typedef struct {
    uint16_t start;             // In words
    uint8_t step;
    uint8_t lines;
} letters_t;

typedef struct {
    uint8_t width;
    uint8_t height;
    uint8_t row;                // From one to the next
    uint8_t light_x;
    uint8_t light_y;            // On the first row
    uint8_t light_height;
    uint8_t lines_y;            // Where the small lines start
    uint8_t texts[SCREEN_TEXTS][2];     // Where they start
    letters_t letters[2];
} layout_t;

/** The second one is for games with a small picture. */
static const layout_t layouts[] = {
    {
        224, 136, 25, 8, 8, 24, 87,
        { { 20, 12 }, { 20, 37 }, { 20, 62 }, { 20, 89 }, { 20, 102 }, { 20, 115 }, { 120, 41 } },
        { LARGE_LETTERS, SMALL_LETTERS },
    },
    {
        168, 86, 14, 3, 4, 14, 48,
        { { 8, 5 }, { 8, 19 }, { 8, 33 }, { 8, 49 }, { 8, 60 }, { 8, 71 }, { 88, 20 } },
        { SMALL_LETTERS, TINY_LETTERS },
    },
};

static struct {
    const layout_t *layout;
    int top;                    // In halves. The rows above aren't there.
    int light;                  // Where it starts, in halves
    uint32_t address;           // Of the first pixel of the layout
    int pixel_size;
    int stride;                 // In bytes
    int shift_x;                // From halves to pixels
    int shift_y;
    uint32_t kept_address;
    uint32_t kept_size;
    uint32_t kept_cart_address;
    uint32_t piece;             // Which part of the kept picture is in there
} screen;

/** Reading the cartridge by the word takes four times as long. Only for uncached reads. */
static uint32_t piece[PIECE_SIZE / sizeof(uint32_t)] __attribute__((aligned(16)));

const char *screen_text[SCREEN_TEXTS];


/** How many pixels of the picture are visible, from where it is on the TV and how much it is enlarged. */
static int visible_pixels (uint32_t limits, uint32_t scale, int halve) {
    int start = (limits >> 16) & VI_POSITION_MASK;
    int end = limits & VI_POSITION_MASK;
    return ((end - start) >> halve) * (int) (scale & VI_SCALE_MASK) >> VI_SCALE_SHIFT;
}

static uint32_t read_pixel (uint32_t address) {
    uint32_t word = cpu_io_read((io32_t *) (uintptr_t) (address & ~3));
    if (screen.pixel_size == 4) {
        return word;
    }
    uint32_t color = (address & 2) ? word : (word >> 16);
    return ((color & 0xF800) << 16) | ((color & 0x07C0) << 13) | ((color & 0x003E) << 10);
}

/** What the game had there. */
static uint32_t read_kept_pixel (uint32_t address) {
    uint32_t start = address & ~(PIECE_SIZE - 1);
    if (screen.piece != start) {
        screen.piece = start;
        cart_load((uint32_t) (uintptr_t) (piece), start - screen.kept_address + screen.kept_cart_address, PIECE_SIZE);
    }
    return read_pixel(PHYSICAL_ADDRESS(piece) + address - start);
}

static void write_pixel (uint32_t address, uint32_t color) {
    if (screen.pixel_size == 4) {
        cpu_io_write((io32_t *) (uintptr_t) (address), color | 0xFF);
    } else {
        cpu_io_write_16(address, ((color >> 16) & 0xF800) | ((color >> 13) & 0x07C0) | ((color >> 10) & 0x003E) | 1);
    }
}

static uint32_t mix (uint32_t under, uint32_t over, int share) {
    if (share <= 0) {
        return under;
    }
    if (share >= FULL) {
        return over;
    }
    const uint32_t half = 0x00FF00FF;
    uint32_t low = (under & half) * (FULL - share) + (over & half) * share;
    uint32_t high = ((under >> 8) & half) * (FULL - share) + ((over >> 8) & half) * share;
    return ((low / FULL) & half) | ((high * (256 / FULL)) & ~half);
}

/** How deep a place is in a box with round corners, all in halves. FULL is a pixel. */
static int get_depth (int x, int y, int width, int height) {
    int from_right = x - (width - ROUND), from_bottom = y - (height - ROUND);
    x = ROUND - x;
    y = ROUND - y;
    x = (from_right > x) ? from_right : x;
    y = (from_bottom > y) ? from_bottom : y;
    x = (x > 0) ? x : 0;
    y = (y > 0) ? y : 0;
    // Half of the difference between the squares, because ROUND is 16
    return FULL / 2 - ((x * x + y * y - ROUND * ROUND) >> 1);
}

bool screen_open (bool in_state, int first_row) {
    uint32_t type = cpu_io_read(&VI->CR) & VI_TYPE_MASK;
    uint32_t origin = cpu_io_read(&VI->MADDR) & (MEMORY_END - 1);
    if (type < VI_CR_TYPE_16) {
        return false;
    }

    int width = visible_pixels(cpu_io_read(&VI->H_LIMITS), cpu_io_read(&VI->H_SCALE), 0);
    int height = visible_pixels(cpu_io_read(&VI->V_LIMITS), cpu_io_read(&VI->V_SCALE), 1);
    screen.pixel_size = (type == VI_CR_TYPE_16) ? 2 : 4;
    // Some games, like Rayman 2, show the first pixels of the next line at the right edge
    int line_width = cpu_io_read(&VI->H_WIDTH) & VI_SCALE_MASK;
    if (width > line_width) {
        width = line_width;
    }
    screen.stride = line_width * screen.pixel_size;
    screen.shift_x = (width > LARGE_WIDTH) ? 0 : 1;
    screen.shift_y = (height > LARGE_HEIGHT) ? 0 : 1;
    if (origin & (screen.pixel_size - 1)) {
        return false;
    }

    for (const layout_t *layout = layouts; layout < (layouts + 2); layout++) {
        screen.layout = layout;
        screen.top = first_row * layout->row * HALVES;
        screen.light = (first_row < SCREEN_ROWS - 1) ? (screen.top + layout->light_y * HALVES) : NO_LIGHT;
        int lines = (layout->height * HALVES - screen.top) >> screen.shift_y;
        int left = (width - ((layout->width * HALVES) >> screen.shift_x)) >> 1;
        int top = (height - lines) >> 1;
        uint32_t start = origin + (top * screen.stride) + (left * screen.pixel_size);
        uint32_t end = start + (lines * screen.stride);
        screen.address = start - (screen.top >> screen.shift_y) * screen.stride;
        screen.kept_address = start & ~7;
        screen.kept_size = ((end + 7) & ~7) - screen.kept_address;
        if ((left >= 0) && (top >= 0) && (end <= PHYSICAL_ADDRESS(in_state ? SCRATCH_ADDRESS : PANEL_ADDRESS)) && (screen.kept_size <= SCREEN_CART_SIZE)) {
            screen.kept_cart_address = in_state ? (STATE_CART_ADDRESS + STATE_MEMORY_OFFSET + screen.kept_address) : SCREEN_CART_ADDRESS;
            screen.piece = 0;
            return cart_store(screen.kept_address, screen.kept_cart_address, screen.kept_size);
        }
    }
    return false;
}

/** The glass, its edge and the light. */
static uint32_t get_color (int x, int y, uint32_t address) {
    const layout_t *layout = screen.layout;
    int light = get_depth(x - layout->light_x * HALVES, y - screen.light, (layout->width - 2 * layout->light_x) * HALVES, layout->light_height * HALVES);
    if (light >= FULL) {
        return COLOR_ACCENT;
    }
    uint32_t color = read_kept_pixel(address);
    int depth = get_depth(x, y - screen.top, layout->width * HALVES, layout->height * HALVES - screen.top);
    uint32_t glass = mix(color, COLOR_SMOKE, SMOKE);
    return mix(mix(mix(color, COLOR_EDGE, depth), glass, depth - FULL), COLOR_ACCENT, light);
}

/** One line of pixels. y is the distance to the top of the text. */
static void draw_text (const letters_t *letters, const char *text, uint32_t address, unsigned int y, uint32_t color) {
    if (!text || (y >= letters->lines)) {
        return;
    }
    for (; *text; text++) {
        uint32_t word = 0;
        uint32_t place = letters->start * 8 + ((*text - ' ') * letters->lines + y) * letters->step;
        for (int x = 0; x < letters->step; x += 1 << screen.shift_x) {
            if ((x == 0) || ((place + x) % 8 == 0)) {
                word = cpu_io_read((io32_t *) (uintptr_t) (LETTERS_CART_ADDRESS + (place + x) / 8 * 4));
            }
            uint32_t share = (word >> (28 - (place + x) % 8 * 4)) & 0xF;
            write_pixel(address, mix(read_pixel(address), color, share * 9 / 4));
            address += screen.pixel_size;
        }
    }
}

/** Both in halves. */
static void draw_part (int y, int end) {
    const layout_t *layout = screen.layout;
    y = (y < screen.top) ? screen.top : y;
    for (; y < end; y += 1 << screen.shift_y) {
        uint32_t line = screen.address + (y >> screen.shift_y) * screen.stride;
        uint32_t address = line;
        for (int x = 0; x < (layout->width * HALVES); x += 1 << screen.shift_x) {
            write_pixel(address, get_color(x + screen.shift_x, y + screen.shift_y, address));
            address += screen.pixel_size;
        }
        if ((y & 15) == 0) {
            screen_is_drawing();
        }
        // The light may cover only a part of a letter
        bool lit = (uint32_t) (y - screen.light) < (layout->light_height * HALVES);
        for (int i = 0; i < SCREEN_TEXTS; i++) {
            int top = layout->texts[i][1] * HALVES;
            bool small = (i >= SCREEN_ROWS);
            draw_text(&layout->letters[small], screen_text[i], line + ((layout->texts[i][0] * HALVES) >> screen.shift_x) * screen.pixel_size, y - top,
                lit ? COLOR_DARK : small ? COLOR_GRAY : COLOR_WHITE);
        }
    }
}

void screen_draw (void) {
    draw_part(0, screen.layout->height * HALVES);
}

void screen_draw_lines (void) {
    draw_part(screen.layout->lines_y * HALVES, screen.layout->height * HALVES - ROUND / 2);
}

bool screen_move_light (int row) {
    const layout_t *layout = screen.layout;
    int from = screen.light;
    int way = (layout->light_y + row * layout->row) * HALVES - from;
    if (way == 0) {
        return true;
    }
    // Three steps for a row. A large picture takes too long to draw for that.
    if ((screen.shift_x & screen.shift_y) && ((way > 4 * HALVES) || (way < -4 * HALVES))) {
        way = (way * 5 >> 4) * HALVES;
    }
    screen.light += way;
    // First the new place, so that the light is always somewhere. The edge can have a line of pixels more.
    int height = layout->light_height * HALVES + 1;
    draw_part(screen.light, screen.light + height);
    if (way > 0) {
        draw_part(from, screen.light);
    } else {
        draw_part(screen.light + height - 1, from + height);
    }
    return false;
}

void screen_close (void) {
    cart_load(screen.kept_address, screen.kept_cart_address, screen.kept_size);
}

void screen_get_kept (uint32_t *start, uint32_t *end) {
    *start = screen.kept_address;
    *end = screen.kept_address + screen.kept_size;
}
