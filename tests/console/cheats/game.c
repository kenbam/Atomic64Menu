/**
 * @file game.c
 * @brief A small game of our own that shows whether the codes in starter.c work
 *
 * It fills some memory again and again, waits, and looks what the cheats made of it. A PC can read the results
 * from the memory of the SC64 at 0x033FF000, where the menu has its heartbeat. An emulator prints them.
 */

#include <stdint.h>

#define IO(address)     (*(volatile uint32_t *)(address))
#define CELL(offset)    (*(volatile uint32_t *)(0x80200000 + (offset)))
#define FILL            (0x11111111)
#define PAGES           (4)
#define PAGE_WORDS      (6)
#define REGISTERS       (28)

static volatile uint32_t fields = 0, other_exceptions = 0;
static uint32_t pages[PAGES][PAGE_WORDS];

void install_vectors (void);
void swap_registers (const uint64_t *loaded, uint64_t *seen);

void game_exception (uint32_t cause) {
    if ((cause & 0x7C) == 0 && (cause & 0x100)) {
        __asm__ volatile ("mtc0 $0, $13");      // From swap_registers
    } else if ((cause & 0x7C) == 0 && (IO(0xA4300008) & 8)) {
        IO(0xA4400010) = 0;     // The picture is done
        fields++;
    } else {
        other_exceptions++;
    }
}

static void wait_fields (uint32_t count) {
    for (uint32_t start = fields; fields - start < count;) {}
}

static void write_cartridge (uint32_t address, uint32_t value) {
    while (IO(0xA4600010) & 3) {}
    IO(0xA0000000 | address) = value;
    while (IO(0xA4600010) & 3) {}
}

static void print_page (int page) {
    static const char digits[] = "0123456789ABCDEF";
    char text[80];
    int length = 0;
    for (const char *name = "PAGE "; *name; name++) {
        text[length++] = *name;
    }
    text[length++] = digits[page];
    for (int i = 0; i < PAGE_WORDS; i++) {
        text[length++] = ' ';
        for (int shift = 28; shift >= 0; shift -= 4) {
            text[length++] = digits[(pages[page][i] >> shift) & 15];
        }
    }
    text[length++] = '\n';
    for (int i = 0; i < length; i += 4) {
        write_cartridge(0x13FF0020 + i, (text[i] << 24) | (text[i + 1] << 16) | (text[i + 2] << 8) | text[i + 3]);
    }
    write_cartridge(0x13FF0014, length);
}

#ifdef LATE_VECTORS
extern uint16_t late_start[], late_end[], late_load[];

/** Some games load the code that writes the vectors later. Before that it lies between two words, where the cheat engine can't find it. */
static void load_vector_code (void) {
    for (int i = 0; &late_start[i] < late_end; i++) {
        late_start[i] = late_load[i];
    }
    for (uint32_t line = (uint32_t)late_start; line < (uint32_t)late_end; line += 16) {
        __asm__ volatile ("cache 0x19, 0(%0); cache 0x10, 0(%0)" :: "r" (line));
    }
}
#endif

static void start_picture (void) {
    volatile uint32_t *screen = (volatile uint32_t *)0xA0300000;
    for (int i = 0; i < 320 * 240 / 2; i++) {
        screen[i] = 0x003F003F;     // Blue
    }
    static const uint32_t registers[] = {
        0x00003202, 0x00300000, 320, 2, 0, 0x03E52239, 0x0000020D, 0x00000C15, 0x0C150C15, 0x006C02EC, 0x002501FF, 0x000E0204, 0x00000200, 0x00000400,
    };
    for (int i = 0; i < 14; i++) {
        IO(0xA4400000 + i * 4) = registers[i];
    }
}

/** Fill the cells, give the cheats time, and keep what is there then. */
static void look (int conditions_true) {
    for (int i = 0; i < 0x80; i += 4) {
        CELL(i) = FILL;
    }
    CELL(0x30) = conditions_true ? 0x01000000 : 0x02000000;
    CELL(0x40) = conditions_true ? 0x12340000 : 0x12350000;
    CELL(0x50) = conditions_true ? 0x02000000 : 0x01000000;
    CELL(0x58) = conditions_true ? 0x12350000 : 0x12340000;
    wait_fields(3);

    static const uint8_t always[] = { 0x00, 0x10, 0x20, 0x60, 0x64, 0x68 };
    for (int i = 0; i < PAGE_WORDS; i++) {
        pages[0][i] = CELL(always[i]);
    }
    pages[1][0 + conditions_true] = CELL(0x34);
    pages[1][2 + conditions_true] = CELL(0x44);
    pages[1][4 + conditions_true] = CELL(0x54);
    pages[2][0 + conditions_true] = CELL(0x5C);
    pages[2][3] = CELL(0x70);
}

/** Lose the cheats while every register has a value with 64 bits. They have to be the same after the cheats are back. */
static void check_registers (void) {
    static uint64_t loaded[REGISTERS + 2], seen[REGISTERS + 2];
    for (uint32_t i = 0; i < REGISTERS + 2; i++) {
        loaded[i] = ((uint64_t)(0x5A000100 + i) << 32) | ((i & 1 ? 0x80000000 : 0) + 0x01010101 * i);
    }
    swap_registers(loaded, seen);
    for (int i = 0; i < REGISTERS; i++) {
        pages[3][0] |= (uint32_t)(seen[i] != loaded[i]) << i;
    }
    pages[3][1] |= (seen[REGISTERS] != loaded[REGISTERS]) | ((seen[REGISTERS + 1] != loaded[REGISTERS + 1]) << 1);
    pages[3][2] = IO(0x807C5C00);   // The mark of the cheats
}

void game_main (void) {
    pages[2][2] = CELL(0x70);       // Before anything of the game writes there
    CELL(0x70) = 0;
    pages[2][4] = IO(0xA0000318);   // How much memory there is
#ifdef LATE_VECTORS
    load_vector_code();
#endif
    install_vectors();
#ifdef CLEAR_MEMORY
    // The cheats are in there. The engine has to notice and get them back from its copy
    for (uint32_t address = 0x80400000; address < 0x80800000; address += 4) {
        IO(address) = 0;
    }
#endif
    start_picture();
    IO(0xA430000C) = 0x80;          // Interrupts of the picture
    __asm__ volatile ("mtc0 %0, $12" :: "r" (0x20000401));

    for (uint32_t round = 1;; round++) {
        look(round & 1);
        check_registers();
        pages[2][5] = other_exceptions;
        if (round < 3) {
            continue;
        }
        int page = (fields / 120) % PAGES;     // 2 seconds each
        write_cartridge(0x133FF000, 0x42454154);
        write_cartridge(0x133FF004, page * 1000000 + round);
        for (int i = 0; i < PAGE_WORDS; i++) {
            write_cartridge(0x133FF008 + i * 4, pages[page][i]);
        }
        if (round % 60 < PAGES) {
            print_page(round % 60);
        }
    }
}
