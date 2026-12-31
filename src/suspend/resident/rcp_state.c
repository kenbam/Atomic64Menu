/**
 * @file rcp_state.c
 * @brief Registers of the graphics, sound and interface chips for a state
 * @ingroup suspend
 *
 * Based on SC64 Save States by John Steinmeyer, state_capture and state_finish_load in hook.c.
 * https://github.com/john-steinmeyer/sc64-savestates, commit 53e1ff9a
 * Changed: only for a state taken at the start of a picture with all chips idle, which leaves out every
 * interrupt that would have to be raised again, and without a record of the sound that was playing.
 */

#include "config.h"
#include "hardware.h"
#include "joybus.h"
#include "rcp_state.h"
#include "sound_speed.h"

#define REGISTER(address)       ((io32_t *) (address))
#define MI_MODE                 REGISTER(0x04300000)
#define MI_MODE_CLEAR_DP        (1 << 11)
#define MI_INTERRUPT            REGISTER(0x04300008)
#define MI_INTERRUPT_DP         (1 << 5)
#define MI_MASK                 REGISTER(0x0430000C)
#define MI_INTERRUPTS           (6)
#define SI_DRAM_ADDR            REGISTER(0x04800000)
#define SI_PIF_ADDR_WRITE       REGISTER(0x04800010)
#define SI_STATUS               REGISTER(0x04800018)
#define SI_STATUS_BUSY          (0x0003)
#define SI_TIMEOUT_MS           (20)
#define PIF_RAM_ADDRESS         (0x1FC007C0)
#define SI_ADDRESS_ADDED        (0x38)          // By a console, not by emulators

#define SP_SIGNALS              (8)
#define DPC_SR_BUSY             (DPC_SR_PIPE_BUSY | DPC_SR_DMA_BUSY)    // The guard says when CMD_BUSY means nothing
#define RDP_SYNC_FULL           (0xE9)
#define RDP_SYNC_PIPE           (0xE7)
#define RDP_TIMEOUT_MS          (20)

#define SAMPLE_CLOCKS_MIN       (132)           // Two for each bit and channel, see osAiSetFrequency() in libultra
#define BIT_CLOCKS_MAX          (16)

#define VI_CURR_LINE_INDEX      (4)

static uint32_t get_dacrate (uint32_t sound_speed) {
    static const uint32_t video_clocks[] = { 49656530, 48681812, 48628316 };    // PAL, NTSC, MPAL
    uint64_t clocks = (uint64_t) (video_clocks[(config.tv_type <= 2) ? config.tv_type : 1]) * sound_speed;
    uint64_t ticks_per_second = (uint64_t) (TICKS_PER_MS * 1000) * SOUND_SPEED_ONE;
    return sound_speed ? (((clocks + ticks_per_second / 2) / ticks_per_second) - 1) : 0;
}

void rcp_save (state_header_t *header, uint32_t sound_speed) {
    header->mi_mask = cpu_io_read(MI_MASK);
    header->sp_status = cpu_io_read(&SP->SR);
    header->sp_pc = cpu_io_read(&SP->PC);
    header->dpc_status = cpu_io_read(&DPC->SR);
    header->dpc_start = cpu_io_read(&DPC->START);
    header->dpc_end = cpu_io_read(&DPC->END);
    header->dpc_current = cpu_io_read(&DPC->CURRENT);
    header->si_dram_addr = cpu_io_read(SI_DRAM_ADDR);
    for (int i = 0; i < 14; i++) {
        header->vi[i] = cpu_io_read(&((io32_t *) (VI))[i]);
    }
    header->ai_dacrate = get_dacrate(sound_speed);
}

static void load_interrupt_mask (uint32_t mask) {
    uint32_t write = 0;
    for (int i = 0; i < MI_INTERRUPTS; i++) {
        write |= ((mask & (1 << i)) ? 2 : 1) << (2 * i);
    }
    cpu_io_write(MI_MASK, write);
}

static void load_sp_status (uint32_t status) {
    uint32_t write = SP_SR_CLR_INTR | ((status & SP_SR_INTR_BREAK) ? SP_SR_SET_INTR_BREAK : SP_SR_CLR_INTR_BREAK);
    if (!(status & SP_SR_BROKE)) {
        write |= SP_SR_CLR_BROKE;
    }
    for (int i = 0; i < SP_SIGNALS; i++) {
        write |= (status & (SP_SR_SIG0 << i)) ? (SP_SR_SET_SIG0 << (2 * i)) : (SP_SR_CLR_SIG0 << (2 * i));
    }
    cpu_io_write(&SP->SR, write);
}

static uint32_t get_rdp_command (bool in_dmem, uint32_t address) {
    return cpu_io_read(REGISTER(in_dmem ? (SP_MEM_BASE + address) : address)) >> 24;
}

static bool wait_for_rdp (void) {
    uint32_t start = ticks();
    while (cpu_io_read(&DPC->SR) & DPC_SR_BUSY) {
        if (timed_out(start, RDP_TIMEOUT_MS)) {
            return false;
        }
    }
    return true;
}

/**
 * Games let the RDP go on where its last list ended, without telling it the place again. That list nearly always ends
 * with a full sync, in some games with a pipe sync behind it. Running that once more puts the RDP there, idle. Without a full sync,
 * the place doesn't matter.
 */
static void load_rdp_position (const state_header_t *header) {
    uint32_t end = header->dpc_end;
    bool in_dmem = header->dpc_status & DPC_SR_XBUS_DMEM_DMA;
    if ((header->dpc_current != end) || (end < 8) || (end > (in_dmem ? sizeof(SP_MEM->DMEM) : STATE_MEMORY_SIZE))) {
        return;
    }
    uint32_t last = end - 8;
    if ((last >= 8) && (get_rdp_command(in_dmem, last) == RDP_SYNC_PIPE)) {
        last -= 8;
    }
    if (get_rdp_command(in_dmem, last) != RDP_SYNC_FULL) {
        return;
    }
    // New commands can hang the RDP while it still runs a full sync
    if (!wait_for_rdp()) {
        return;
    }
    cpu_io_write(MI_MODE, MI_MODE_CLEAR_DP);
    cpu_io_write(&DPC->SR, DPC_SR_CLR_FREEZE);
    cpu_io_write(&DPC->START, last);
    cpu_io_write(&DPC->END, end);
    // The status may not say yet that it is busy, but the interrupt only comes at the end
    uint32_t start = ticks();
    while (!(cpu_io_read(MI_INTERRUPT) & MI_INTERRUPT_DP) && !timed_out(start, RDP_TIMEOUT_MS));
    wait_for_rdp();
}

static void load_sound_speed (uint32_t dacrate) {
    if (dacrate + 1 >= SAMPLE_CLOCKS_MIN) {
        uint32_t bit_clocks = (dacrate + 1) / (SAMPLE_CLOCKS_MIN / 2);
        cpu_io_write(&AI->DACRATE, dacrate);
        cpu_io_write(&AI->BITRATE, ((bit_clocks > BIT_CLOCKS_MAX) ? BIT_CLOCKS_MAX : bit_clocks) - 1);
    }
}

/** False if there is anything in it besides reading the controllers and asking what they are. */
static bool make_controller_command (uint8_t *block) {
    bool found = false;
    for (int port = 0; port < JOYBUS_PORTS; port++) {
        int start = joybus_find(block, port);
        if (start < 0) {
            continue;
        }
        if ((block[start] != 1) || (block[start + 2] > JOYBUS_READ_BUTTONS)) {
            return false;
        }
        block[start + 1] &= JOYBUS_LENGTH_MASK;
        found = true;
    }
    block[JOYBUS_SIZE - 1] = JOYBUS_RUN;
    return found;
}

/**
 * Games only send a command that is different from their last one, and then read the answers again and again. So the PIF needs
 * the last command of this state. It is still in the memory of the game, with the answers.
 */
static void load_controller_command (uint32_t address) {
    static uint32_t block[JOYBUS_SIZE / sizeof(uint32_t)] __attribute__((aligned(16), section(".more_data")));
    uint32_t words[JOYBUS_SIZE / sizeof(uint32_t)];
    for (uint32_t added = 0; added <= SI_ADDRESS_ADDED; added += SI_ADDRESS_ADDED) {
        uint32_t start = address - added;
        if ((start % 8) || (start > STATE_MEMORY_SIZE - JOYBUS_SIZE)) {
            continue;
        }
        uint32_t first = cpu_io_read(REGISTER(start)) >> 24;
        if ((first != 0xFF) && (first != 1)) {
            continue;
        }
        for (size_t i = 0; i < JOYBUS_SIZE / sizeof(uint32_t); i++) {
            words[i] = cpu_io_read(REGISTER(start + i * sizeof(uint32_t)));
        }
        if (!make_controller_command((uint8_t *) (words))) {
            return;
        }
        for (size_t i = 0; i < JOYBUS_SIZE / sizeof(uint32_t); i++) {
            cpu_io_write(&block[i], words[i]);
        }
        cpu_io_write(SI_DRAM_ADDR, (uint32_t) (block) & 0x1FFFFFFF);
        cpu_io_write(SI_PIF_ADDR_WRITE, PIF_RAM_ADDRESS);
        uint32_t wait_start = ticks();
        while ((cpu_io_read(SI_STATUS) & SI_STATUS_BUSY) && !timed_out(wait_start, SI_TIMEOUT_MS));
        return;
    }
}

void rcp_load (const state_header_t *header) {
    load_interrupt_mask(header->mi_mask);

    cpu_io_write(&DPC->SR, (header->dpc_status & DPC_SR_XBUS_DMEM_DMA) ? DPC_SR_SET_XBUS_DMEM_DMA : DPC_SR_CLR_XBUS_DMEM_DMA);
    load_rdp_position(header);
    cpu_io_write(&DPC->SR, (header->dpc_status & DPC_SR_FREEZE) ? DPC_SR_SET_FREEZE : DPC_SR_CLR_FREEZE);
    load_sp_status(header->sp_status);
    cpu_io_write(&SP->PC, header->sp_pc);

    // The game that was started for this may have another mode, or none yet. Some games only set it when it changes.
    for (int i = 0; i < 14; i++) {
        if (i != VI_CURR_LINE_INDEX) {      // Writing it only clears the interrupt, which is still pending
            cpu_io_write(&((io32_t *) (VI))[i], header->vi[i]);
        }
    }

    // Only the interrupt of the picture is still pending, as it was when the state was taken
    cpu_io_write(MI_MODE, MI_MODE_CLEAR_DP);
    load_controller_command(header->si_dram_addr);
    cpu_io_write(SI_STATUS, 0);
    cpu_io_write(SI_DRAM_ADDR, header->si_dram_addr);
    cpu_io_write(&AI->SR, 0);
    load_sound_speed(header->ai_dacrate);
}
