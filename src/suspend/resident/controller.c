/**
 * @file controller.c
 * @brief Controller 1 for the panel. Nobody else can open it or choose in it.
 *
 * The PIF still has the commands of the game to read the controllers, the panel only opens after such a
 * read. Reading its memory again runs them again, so there is nothing to put back afterwards.
 * @ingroup suspend
 */

#include "controller.h"
#include "hardware.h"
#include "joybus.h"
#include "suspend/auto/auto_game.h"

#define SI_DRAM_ADDR            ((io32_t *) 0x04800000)
#define SI_PIF_ADDR_READ        ((io32_t *) 0x04800004)
#define SI_STATUS               ((io32_t *) 0x04800018)
#define SI_STATUS_BUSY          (0x0003)
#define PIF_RAM_ADDRESS         (0x1FC007C0)

#define SI_TIMEOUT_MS           (20)
#define POLL_MS                 (16)
#define RELEASE_TIMEOUT_MS      (2000)

#define STICK_LIMIT             (40)

static uint32_t buffer[JOYBUS_SIZE / sizeof(uint32_t)] __attribute__((aligned(16)));


static bool si_wait (void) {
    uint32_t start = ticks();
    while (cpu_io_read(SI_STATUS) & SI_STATUS_BUSY) {
        if (timed_out(start, SI_TIMEOUT_MS)) {
            return false;
        }
    }
    return true;
}

#ifdef PANEL_AUTO
static uint32_t read_controller (void) {
#else
uint32_t controller_read (void) {
#endif
    if (!si_wait()) {
        return 0;
    }
    cpu_io_write(SI_DRAM_ADDR, (uint32_t) (buffer) & 0x1FFFFFFF);
    cpu_io_write(SI_PIF_ADDR_READ, PIF_RAM_ADDRESS);
    if (!si_wait()) {
        return 0;
    }

    asm volatile ("" ::: "memory");     // Not before the transfer ended
    const uint8_t *command = (const uint8_t *) (UNCACHED_ADDRESS((uint32_t) (buffer)));
    for (int i = 0; (i < 5) && (*command >= JOYBUS_NOTHING); i++) {     // As many as in stub.S
        command++;
    }
    // Without a controller, the number of bytes to receive has the error in it
    if ((command[1] != 4) || (command[2] != JOYBUS_READ_BUTTONS)) {
        return 0;
    }
    uint32_t buttons = ((command[3] << 8) | command[4]) & BUTTON_ANY;
    int8_t stick_y = command[6];
    if (stick_y > STICK_LIMIT) {
        buttons |= BUTTON_UP;
    } else if (stick_y < -STICK_LIMIT) {
        buttons |= BUTTON_DOWN;
    }
    return buttons;
}

#ifdef PANEL_AUTO
uint32_t controller_real_buttons;

/** The plan presses the buttons, but the real controller is read too. */
uint32_t controller_read (void) {
    static uint32_t reads = 0;
    uint32_t buttons = read_controller();
    controller_real_buttons |= buttons;
    return (auto_ram->magic == AUTO_RAM_MAGIC) ? auto_ram->buttons(reads++) : buttons;
}
#endif

void controller_wait_for_release (void) {
    uint32_t start = ticks();
    while (controller_read() && !timed_out(start, RELEASE_TIMEOUT_MS)) {
        wait_ms(POLL_MS);
    }
}
