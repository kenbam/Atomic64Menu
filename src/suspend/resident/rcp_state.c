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
#define PIF_SIZE                (64)
#define PIF_RUN                 (1)             // In the last byte
#define PIF_END                 (0xFE)
#define PIF_SKIP                (0xC0)          // Bytes from here on, and 0, aren't the start of a command
#define PIF_LENGTH_MASK         (0x3F)          // The other bits are the errors of the last answer
#define PIF_READ_BUTTONS        (1)             // 0 asks what is connected
#define SI_ADDRESS_ADDED        (0x38)          // By a console, not by emulators

#define SP_SIGNALS              (8)
#define DPC_SR_BUSY             (DPC_SR_PIPE_BUSY | DPC_SR_CMD_BUSY | DPC_SR_DMA_BUSY)
#define RDP_SYNC_FULL           (0xE9)
#define RDP_TIMEOUT_MS          (20)

#define SAMPLE_CLOCKS_MIN       (132)           // Two for each bit and channel, see osAiSetFrequency() in libultra
#define BIT_CLOCKS_MAX          (16)

#define SILENCE_SIZE            (4096)
#define SILENCE_SEARCH_START    (0x400)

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
 * with a full sync. Running it once more puts the RDP there, idle. Without one, the place doesn't matter.
 */
static void load_rdp_position (const state_header_t *header) {
    uint32_t end = header->dpc_end;
    bool in_dmem = header->dpc_status & DPC_SR_XBUS_DMEM_DMA;
    if ((header->dpc_current != end) || (end < 8) || (end > (in_dmem ? sizeof(SP_MEM->DMEM) : STATE_MEMORY_SIZE))) {
        return;
    }
    uint32_t last = end - 8;
    if ((cpu_io_read(REGISTER(in_dmem ? (SP_MEM_BASE + last) : last)) >> 24) != RDP_SYNC_FULL) {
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

/**
 * The sound ran out meanwhile. Some games only play on after the interrupt at the end of it, others want to find the sound
 * chip busy. So it gets some silence from the memory of the game.
 */
static void play_silence (void) {
    uint32_t found = 0;
    for (uint32_t end = SILENCE_SEARCH_START; end < PHYSICAL_ADDRESS(SCRATCH_ADDRESS);) {
        found = cpu_io_read(REGISTER(end)) ? 0 : (found + sizeof(uint32_t));
        end += sizeof(uint32_t);
        if ((found >= SILENCE_SIZE) && (end % 8 == 0)) {
            if (!(cpu_io_read(&AI->SR) & AI_SR_FIFO_FULL)) {
                cpu_io_write(&AI->MADDR, end - SILENCE_SIZE);
                cpu_io_write(&AI->LEN, SILENCE_SIZE);
            }
            return;
        }
    }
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
    for (int i = 0; (i < PIF_SIZE - 3) && (block[i] != PIF_END);) {
        if ((block[i] == 0) || (block[i] >= PIF_SKIP)) {
            i++;
            continue;
        }
        if ((block[i] != 1) || (block[i + 2] > PIF_READ_BUTTONS)) {
            return false;
        }
        block[i + 1] &= PIF_LENGTH_MASK;
        i += 2 + block[i] + block[i + 1];
        found = true;
    }
    block[PIF_SIZE - 1] = PIF_RUN;
    return found;
}

/**
 * Games only send a command that is different from their last one, and then read the answers again and again. So the PIF needs
 * the last command of this state. It is still in the memory of the game, with the answers.
 */
static void load_controller_command (uint32_t address) {
    static uint32_t block[PIF_SIZE / sizeof(uint32_t)] __attribute__((aligned(16), section(".more_data")));
    uint32_t words[PIF_SIZE / sizeof(uint32_t)];
    for (uint32_t added = 0; added <= SI_ADDRESS_ADDED; added += SI_ADDRESS_ADDED) {
        uint32_t start = address - added;
        if ((start % 8) || (start > STATE_MEMORY_SIZE - PIF_SIZE) || (cpu_io_read(REGISTER(start)) >> 16) != 0xFF01) {
            continue;
        }
        for (size_t i = 0; i < PIF_SIZE / sizeof(uint32_t); i++) {
            words[i] = cpu_io_read(REGISTER(start + i * sizeof(uint32_t)));
        }
        if (!make_controller_command((uint8_t *) (words))) {
            return;
        }
        for (size_t i = 0; i < PIF_SIZE / sizeof(uint32_t); i++) {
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

    // The rest of the picture alternates in interlaced modes, and the game sets it again for the next one
    cpu_io_write(&VI->CR, header->vi[0]);
    cpu_io_write(&VI->MADDR, header->vi[1]);
    cpu_io_write(&VI->H_WIDTH, header->vi[2]);
    cpu_io_write(&VI->H_SCALE, header->vi[12]);

    // Only the interrupt of the picture is still pending, as it was when the state was taken
    cpu_io_write(MI_MODE, MI_MODE_CLEAR_DP);
    load_controller_command(header->si_dram_addr);
    cpu_io_write(SI_STATUS, 0);
    cpu_io_write(SI_DRAM_ADDR, header->si_dram_addr);
    cpu_io_write(&AI->SR, 0);
    load_sound_speed(header->ai_dacrate);
    play_silence();
}
