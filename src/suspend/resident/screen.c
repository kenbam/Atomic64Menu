/**
 * @file screen.c
 * @brief Draws the panel over the picture of the game
 * @ingroup suspend
 */

#include "cart.h"
#include "font.h"
#include "hardware.h"
#include "screen.h"
#include "state_format.h"

#define MEMORY_END              (0x00800000)

#define VI_TYPE_MASK            (0x3)
#define VI_POSITION_MASK        (0x3FF)
#define VI_SCALE_MASK           (0xFFF)
#define VI_SCALE_ONE            (1024)

// In letter pixels
#define CELL_WIDTH              (FONT_WIDTH + 1)
#define CELL_HEIGHT             (FONT_HEIGHT + 5)
#define MARGIN                  (6)
#define WIDTH                   (SCREEN_COLUMNS * CELL_WIDTH + 2 * MARGIN)
#define HEIGHT                  (SCREEN_ROWS * CELL_HEIGHT + 2 * MARGIN)

// Pictures with more pixels than this get letters of twice the size
#define LARGE_WIDTH             (500)
#define LARGE_HEIGHT            (400)

#define FRAME                   (2)
#define BAR_HEIGHT              (FONT_HEIGHT + 4)

#define COLOR_BACKGROUND        (0x081020FF)
#define COLOR_SELECTED          (0x2F66D0FF)
#define COLOR_FRAME             (0xD0D0DCFF)
#define COLOR_TEXT              (0xFFFFFFFF)

static struct {
    uint32_t address;           // Of the top left pixel of the panel
    int pixel_size;
    int stride;                 // In bytes
    int scale_x;
    int scale_y;
    uint32_t kept_address;
    uint32_t kept_size;
    uint32_t kept_cart_address;
} screen;


/** How many pixels of the picture are visible, from where it is on the TV and how much it is enlarged. */
static int visible_pixels (uint32_t limits, uint32_t scale, int positions_per_pixel) {
    int start = (limits >> 16) & VI_POSITION_MASK;
    int end = limits & VI_POSITION_MASK;
    return (end - start) / positions_per_pixel * (int) (scale & VI_SCALE_MASK) / VI_SCALE_ONE;
}

static uint16_t to_16_bits (uint32_t color) {
    return ((color >> 16) & 0xF800) | ((color >> 13) & 0x07C0) | ((color >> 10) & 0x003E) | 1;
}

static void fill (int x, int y, int width, int height, uint32_t color) {
    uint32_t line = screen.address + (y * screen.scale_y * screen.stride) + (x * screen.scale_x * screen.pixel_size);
    for (int i = 0; i < (height * screen.scale_y); i++) {
        for (int j = 0; j < (width * screen.scale_x); j++) {
            if (screen.pixel_size == 2) {
                ((volatile uint16_t *) UNCACHED_ADDRESS(line))[j] = to_16_bits(color);
            } else {
                ((volatile uint32_t *) UNCACHED_ADDRESS(line))[j] = color;
            }
        }
        line += screen.stride;
    }
}

bool screen_open (bool in_state) {
    uint32_t type = cpu_io_read(&VI->CR) & VI_TYPE_MASK;
    uint32_t origin = cpu_io_read(&VI->MADDR) & (MEMORY_END - 1);
    if (type < VI_CR_TYPE_16) {
        return false;
    }

    int width = visible_pixels(cpu_io_read(&VI->H_LIMITS), cpu_io_read(&VI->H_SCALE), 1);
    int height = visible_pixels(cpu_io_read(&VI->V_LIMITS), cpu_io_read(&VI->V_SCALE), 2);
    screen.pixel_size = (type == VI_CR_TYPE_16) ? 2 : 4;
    // Some games, like Rayman 2, show the first pixels of the next line at the right edge
    int line_width = cpu_io_read(&VI->H_WIDTH) & VI_SCALE_MASK;
    if (width > line_width) {
        width = line_width;
    }
    screen.stride = line_width * screen.pixel_size;
    screen.scale_x = (width > LARGE_WIDTH) ? 2 : 1;
    screen.scale_y = (height > LARGE_HEIGHT) ? 2 : 1;

    int left = (width - WIDTH * screen.scale_x) / 2;
    int top = (height - HEIGHT * screen.scale_y) / 2;
    if ((left < 0) || (top < 0) || (origin % screen.pixel_size)) {
        return false;
    }

    screen.address = origin + (top * screen.stride) + (left * screen.pixel_size);
    uint32_t end = screen.address + (HEIGHT * screen.scale_y * screen.stride);
    screen.kept_address = screen.address & ~7;
    screen.kept_size = ((end + 7) & ~7) - screen.kept_address;
    if ((end > PHYSICAL_ADDRESS(in_state ? SCRATCH_ADDRESS : PANEL_ADDRESS)) || (screen.kept_size > SCREEN_CART_SIZE)) {
        return false;
    }
    screen.kept_cart_address = in_state ? (STATE_CART_ADDRESS + STATE_MEMORY_OFFSET + screen.kept_address) : SCREEN_CART_ADDRESS;
    if (!cart_store(screen.kept_address, screen.kept_cart_address, screen.kept_size)) {
        return false;
    }

    fill(0, 0, WIDTH, HEIGHT, COLOR_FRAME);
    fill(FRAME, FRAME, WIDTH - 2 * FRAME, HEIGHT - 2 * FRAME, COLOR_BACKGROUND);
    return true;
}

void screen_draw_text (int row, const char *text, bool selected) {
    int y = MARGIN + row * CELL_HEIGHT + (CELL_HEIGHT - FONT_HEIGHT) / 2;
    int bar_y = y - (BAR_HEIGHT - FONT_HEIGHT) / 2;
    fill(2 * FRAME, bar_y, WIDTH - 4 * FRAME, BAR_HEIGHT, selected ? COLOR_SELECTED : COLOR_BACKGROUND);
    for (int x = MARGIN; *text; text++, x += CELL_WIDTH) {
        const uint8_t *letter = font_get_letter(*text);
        for (int i = 0; i < (FONT_WIDTH * FONT_HEIGHT); i++) {
            int column = i % FONT_WIDTH;
            int line = i / FONT_WIDTH;
            if (letter[line] & (1 << (FONT_WIDTH - 1 - column))) {
                fill(x + column, y + line, 1, 1, COLOR_TEXT);
            }
        }
    }
}

void screen_close (void) {
    cart_load(screen.kept_address, screen.kept_cart_address, screen.kept_size);
}

void screen_get_kept (uint32_t *start, uint32_t *end) {
    *start = screen.kept_address;
    *end = screen.kept_address + screen.kept_size;
}
