/**
 * @file menu_start.c
 * @brief Starts the menu from inside a game. Does the same as boot.c, but in a game nothing is certain to stop.
 * @ingroup suspend
 */

#include "boot/boot.h"
#include "boot/reboot.h"
#include "cart.h"
#include "hardware.h"
#include "menu_start.h"

#define MI_MASK                 ((io32_t *) 0x0430000C)
#define MI_MASK_CLEAR_ALL       (0x0555)

#define STATUS_COP1_COP0_FR     (0x34000000)

// Clears the signals and the interrupt too
#define SP_SR_STOP              (0x00AAAAAE)

#define RSP_BREAK               (0x0000000D)

#define STOP_TIMEOUT_MS         (100)
#define IPL3_START              (16)            // In words
#define IPL3_END                (1024)

// The bootloader of the SC64 has the IPL3 of a CIC 6102
#define BOOTLOADER_CIC_SEED     (0x3F)


/** Waits until the masked bits of a register are 0. */
static void wait_for_clear (io32_t *reg, uint32_t mask) {
    uint32_t start = ticks();
    while ((cpu_io_read(reg) & mask) && !timed_out(start, STOP_TIMEOUT_MS));
}

/** Ends a branch that the RSP was halted in, see boot_end_rsp_branch() in boot.c. A game can be in the middle of anything. */
static void end_rsp_branch (void) {
    for (size_t i = 0; i < sizeof(SP_MEM->IMEM) / sizeof(SP_MEM->IMEM[0]); i++) {
        cpu_io_write(&SP_MEM->IMEM[i], RSP_BREAK);
    }
    cpu_io_write(&SP->SR, SP_SR_CLR_BROKE | SP_SR_CLR_HALT);
    for (int i = 0; i < 1000 && !(cpu_io_read(&SP->SR) & SP_SR_BROKE); i++);
    cpu_io_write(&SP->SR, SP_SR_STOP);
    cpu_io_write(&SP->PC, 0);
}

void menu_start (uint32_t tv_type) {
    cpu_io_write(MI_MASK, MI_MASK_CLEAR_ALL);

    cpu_io_write(&SP->SR, SP_SR_STOP);
    wait_for_clear(&SP->DMA_BUSY, 1);
    cpu_io_write(&SP->SEMAPHORE, 0);
    end_rsp_branch();

    cpu_io_write(&PI->SR, PI_SR_CLR_INTR | PI_SR_RESET);
    wait_for_clear(&VI->CURR_LINE, ~VI_CURR_LINE_FIELD);
    cpu_io_write(&VI->V_INTR, 0x3FF);
    cpu_io_write(&VI->H_LIMITS, 0);
    cpu_io_write(&VI->CURR_LINE, 0);
    cpu_io_write(&AI->MADDR, 0);
    cpu_io_write(&AI->LEN, 0);
    wait_for_clear(&DPC->SR, DPC_SR_PIPE_BUSY);

    size_t reboot_words = (size_t) (&reboot_size) / sizeof(uint32_t);
    for (size_t i = 0; i < reboot_words; i++) {
        cpu_io_write(&SP_MEM->IMEM[i], (&reboot_start)[i]);
    }

    // The slowest timing, until the real one is known
    cpu_io_write(&PI->DOM[0].LAT, 0xFF);
    cpu_io_write(&PI->DOM[0].PWD, 0xFF);
    cpu_io_write(&PI->DOM[0].PGS, 0x0F);
    cpu_io_write(&PI->DOM[0].RLS, 0x03);
    uint32_t pi_config = cart_read(ROM_CART_BASE);
    cpu_io_write(&PI->DOM[0].LAT, pi_config & 0xFF);
    cpu_io_write(&PI->DOM[0].PWD, pi_config >> 8);
    cpu_io_write(&PI->DOM[0].PGS, pi_config >> 16);
    cpu_io_write(&PI->DOM[0].RLS, pi_config >> 20);

    for (int i = IPL3_START; i < IPL3_END; i++) {
        cpu_io_write(&SP_MEM->DMEM[i], cart_read((uint32_t) (&ROM_CART[i])));
    }

    register uint32_t keep_rdram asm ("a0") = false;
    register uint32_t boot_device asm ("s3") = BOOT_DEVICE_TYPE_ROM;
    register uint32_t tv asm ("s4") = tv_type;
    register uint32_t reset_type asm ("s5") = BOOT_RESET_TYPE_COLD;
    register uint32_t cic_seed asm ("s6") = BOOTLOADER_CIC_SEED;
    register uint32_t version asm ("s7") = (tv_type == BOOT_TV_TYPE_PAL) ? 6 : (tv_type == BOOT_TV_TYPE_NTSC) ? 1 : 4;

    asm volatile (
        ".set push \n"
        ".set hardfloat \n"
        "mtc0 %[status], $12 \n"
        "nop \n"
        "nop \n"
        "nop \n"
        "ctc1 $zero, $f31 \n"
        "la $t3, reboot \n"
        "jr $t3 \n"
        ".set pop \n" ::
        [status] "r" (STATUS_COP1_COP0_FR),
        "r" (keep_rdram), "r" (boot_device), "r" (tv), "r" (reset_type), "r" (cic_seed), "r" (version) :
        "t3"
    );
    __builtin_unreachable();
}
