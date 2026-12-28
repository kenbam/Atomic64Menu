/*
 * Does the memory of the SC64 keep a suspended game while the console restarts into the menu?
 *
 * Fills the place of the state (src/suspend/resident/layout.h) with a pattern, restarts the way the panel does, and compares.
 * With make AUTO=1 it starts without a press of A. After ROUNDS restarts into this test it can do it once more through the menu. Start the test again there to see the result.
 */
#include <libdragon.h>

#include "boot/boot.h"
#include "flashcart/sc64/sc64_ll.h"
#include "layout.h"
#include "menu_start.h"
#include "state_format.h"

#define ROUNDS              5
#define BLOCK_SIZE          (64 * 1024)
#define SC64_REG(offset)    (SC64_REGS_ADDRESS + (offset))
#define SC64_TRIES          1000

// Behind everything else that this menu keeps in the memory of the cartridge
#define NOTE_ADDRESS        (RESIDENT_CART_ADDRESS + 0xF000)
#define NOTE_MAGIC          0x4D454D31      // MEM1
#define NOTE_WORDS          4
#define ROUNDS_DONE         99

typedef struct {
    uint32_t magic;
    uint32_t round;         // Which pattern is in memory. After ROUNDS it went through the menu.
    uint32_t wrong_words;   // In all rounds
    uint32_t check;         // The others added up
} note_t;

static uint32_t block[BLOCK_SIZE / sizeof(uint32_t)] __attribute__((aligned(16)));


static bool sc64_wait (void) {
    for (int i = 0; i < SC64_TRIES; i++) {
        if (!(io_read(SC64_REG(0x00)) & (1U << 31))) {
            return true;
        }
        wait_ms(1);
    }
    return false;
}

static bool sc64_set (sc64_cfg_id_t id, uint32_t value) {
    if (!sc64_wait()) {
        return false;
    }
    io_write(SC64_REG(0x04), id);
    io_write(SC64_REG(0x08), value);
    io_write(SC64_REG(0x00), 'C');
    return sc64_wait() && !(io_read(SC64_REG(0x00)) & (1 << 30));
}

/** Different in each word and in each round. */
static uint32_t pattern (uint32_t offset, uint32_t round) {
    uint32_t value = (offset + round * 0x01000193) * 0x9E3779B1;
    return value ^ (value >> 15);
}

static bool read_note (note_t *note) {
    uint32_t *words = (uint32_t *) (note);
    for (int i = 0; i < NOTE_WORDS; i++) {
        words[i] = io_read(NOTE_ADDRESS + i * sizeof(uint32_t));
    }
    return note->magic == NOTE_MAGIC && note->check == note->magic + note->round + note->wrong_words;
}

static void write_note (uint32_t magic, uint32_t round, uint32_t wrong_words) {
    uint32_t words[NOTE_WORDS] = { magic, round, wrong_words, magic + round + wrong_words };
    for (int i = 0; i < NOTE_WORDS; i++) {
        io_write(NOTE_ADDRESS + i * sizeof(uint32_t), words[i]);
    }
}

static void fill (uint32_t round) {
    for (uint32_t offset = 0; offset < STATE_SIZE; offset += BLOCK_SIZE) {
        for (size_t i = 0; i < BLOCK_SIZE / sizeof(uint32_t); i++) {
            block[i] = pattern(offset + i * sizeof(uint32_t), round);
        }
        data_cache_hit_writeback(block, BLOCK_SIZE);
        dma_write_raw_async(block, STATE_CART_ADDRESS + offset, BLOCK_SIZE);
        dma_wait();
    }
}

/** Returns how many words are not what fill() wrote. */
static uint32_t compare (uint32_t round) {
    uint32_t wrong = 0, first = 0, last = 0;
    for (uint32_t offset = 0; offset < STATE_SIZE; offset += BLOCK_SIZE) {
        data_cache_hit_writeback_invalidate(block, BLOCK_SIZE);
        dma_read(block, STATE_CART_ADDRESS + offset, BLOCK_SIZE);
        for (size_t i = 0; i < BLOCK_SIZE / sizeof(uint32_t); i++) {
            uint32_t at = offset + i * sizeof(uint32_t);
            if (block[i] != pattern(at, round)) {
                first = wrong ? first : at;
                last = at;
                wrong++;
            }
        }
    }
    if (wrong) {
        printf("  %lu wrong words, from %08lX to %08lX\n", wrong, STATE_CART_ADDRESS + first, STATE_CART_ADDRESS + last);
    }
    return wrong;
}

/** Fills the memory and restarts, into this test or into the menu. Only returns if that fails. */
static void start_round (uint32_t round, uint32_t wrong_words, sc64_boot_mode_t mode) {
    if (!sc64_set(CFG_ID_ROM_WRITE_ENABLE, true)) {
        printf("The SC64 did not answer.\n");
        return;
    }
    fill(round);
    printf("Checking what was written...\n");
    if (compare(round)) {
        printf("It is wrong before the restart. Writing doesn't work.\n");
        return;
    }
    write_note(NOTE_MAGIC, round, wrong_words);
    if (!sc64_set(CFG_ID_ROM_WRITE_ENABLE, false) || !sc64_set(CFG_ID_BOOT_MODE, mode) || !sc64_set(CFG_ID_BOOTLOADER_SWITCH, true)) {
        printf("The SC64 did not answer.\n");
        return;
    }
    disable_interrupts();
    menu_start(get_tv_type());
}

static void wait_for_a (void) {
#ifdef AUTO
    static bool has_started = false;
    if (!has_started) {
        has_started = true;
        return;
    }
#endif
    while (true) {
        joypad_poll();
        if (joypad_get_buttons_pressed(JOYPAD_PORT_1).a) {
            return;
        }
        wait_ms(16);
    }
}

static void finish (uint32_t wrong_words) {
#ifdef AUTO
    // For panel_auto.py, which reads the note and the pattern
    sc64_set(CFG_ID_ROM_WRITE_ENABLE, true);
    write_note(NOTE_MAGIC, ROUNDS_DONE, wrong_words);
    sc64_set(CFG_ID_ROM_WRITE_ENABLE, false);
#endif
    printf("\n%s\n\n", wrong_words ? "FAILED. The memory did not keep the pattern." : "PASSED. The memory kept everything.");
    printf("A: once more, but through the menu.\nThen start this test again in the menu.\n");
    wait_for_a();
    printf("\nFilling 8 MB...\n");
    start_round(ROUNDS + 1, wrong_words, BOOT_MODE_MENU);
}

int main (void) {
    console_init();
    console_set_render_mode(RENDER_AUTOMATIC);
    joypad_init();

    io_write(SC64_REG(SC64_REG_KEY), SC64_KEY_RESET);
    io_write(SC64_REG(SC64_REG_KEY), SC64_KEY_UNLOCK_1);
    io_write(SC64_REG(SC64_REG_KEY), SC64_KEY_UNLOCK_2);

    printf("Memory of the SC64 through a restart\n\n");
    note_t note;
    if (!read_note(&note)) {
        printf("%d rounds, about 10 seconds each.\nThe screen goes black in between.\n\nA: start\n", ROUNDS);
        wait_for_a();
        printf("\nRound 1: filling 8 MB...\n");
        start_round(1, 0, BOOT_MODE_ROM);
    } else if (note.round > ROUNDS) {
        printf("Back from the menu. Comparing 8 MB...\n");
        uint32_t wrong = compare(note.round);
        printf("\n%s\n", wrong ? "The menu wrote there, or it was not kept." : "PASSED. It was kept through the menu too.");
        printf("\nThe menu loads covers and games ahead into\nthis memory, so wrong words are expected if\nit was open for more than a moment.\n");
        sc64_set(CFG_ID_ROM_WRITE_ENABLE, true);
        write_note(0, 0, 0);
        sc64_set(CFG_ID_ROM_WRITE_ENABLE, false);
    } else {
        printf("Round %lu: comparing 8 MB...\n", note.round);
        uint32_t wrong = compare(note.round);
        printf("  %s\n", wrong ? "NOT kept" : "kept");
        wrong += note.wrong_words;
        if (note.round < ROUNDS) {
            printf("Round %lu: filling 8 MB...\n", note.round + 1);
            start_round(note.round + 1, wrong, BOOT_MODE_ROM);
        } else {
            sc64_set(CFG_ID_BOOT_MODE, BOOT_MODE_MENU);
            finish(wrong);
        }
    }
    printf("\nThe reset button goes back to the menu.\n");
    sc64_set(CFG_ID_BOOT_MODE, BOOT_MODE_MENU);
    while (true);
}
