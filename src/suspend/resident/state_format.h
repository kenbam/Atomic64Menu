/**
 * @file state_format.h
 * @brief A suspended game, in cartridge memory and in its file
 * @ingroup suspend
 *
 * The header, the two memories of the RSP, then the 8 MB of the console. Which values are needed is from
 * SC64 Save States by John Steinmeyer.
 */

#ifndef SUSPEND_STATE_FORMAT_H__
#define SUSPEND_STATE_FORMAT_H__

#include <stddef.h>
#include <stdint.h>

#include "layout.h"

#define STATE_MAGIC             (0x4E363453)    // N64S
/** @brief Goes up when anything in here or the memory addresses in layout.h change. */
#define STATE_VERSION           (7)

#define STATE_HEADER_SIZE       (0x1000)
#define STATE_RSP_OFFSET        (STATE_HEADER_SIZE)
#define STATE_RSP_SIZE          (0x2000)
#define STATE_MEMORY_OFFSET     (STATE_RSP_OFFSET + STATE_RSP_SIZE)
#ifndef STATE_MEMORY_SIZE       // Smaller in the tests
#define STATE_MEMORY_SIZE       (0x800000)
#endif
#define STATE_SIZE              (STATE_MEMORY_OFFSET + STATE_MEMORY_SIZE)

/** @brief A state in cartridge memory is either new and has to get to the SD card, or comes from there. */
#define STATE_IS_NEW            (0x4E455720)
#define STATE_IS_KEPT           (0x4B455054)

typedef struct {
    uint32_t sum;
    uint32_t sum_of_sums;       /**< Notices words in the wrong place */
} state_checksum_t;

#define PLACES_LENGTH           (64)

/** @brief A file can change without its header, for example with a translation. */
typedef struct {
    uint32_t size;
    state_checksum_t pieces;    /**< Of some pieces from all over the ROM, as the game reads it */
} state_rom_file_t;

/** @brief What only the menu knows about the game that is suspended. */
typedef struct {
    char places[PLACES_LENGTH]; /**< Folder of the player who plays */
    state_rom_file_t rom_file;
} state_origin_t;

_Static_assert(sizeof(state_origin_t) % sizeof(uint32_t) == 0, "It is copied in words");

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t purpose;
    uint32_t size;              /**< Of the file */
    uint32_t memory_size;       /**< Of the console, 8 MB with the Expansion Pak */
    uint32_t rom[4];            /**< The words at 0x10, 0x14, 0x38 and 0x3C of the ROM */
    state_origin_t origin;
    state_checksum_t body;      /**< Everything behind the header */
    state_checksum_t save;      /**< The save on the cartridge at that moment */
    uint32_t suspended_at;      /**< Seconds since 1970. Set by the menu. */

    uint32_t status, epc, count, compare, watch, entry_hi, wired, fpu_status;
    uint32_t vector;            /**< The first word of the exception handler, see stub.S */
    uint32_t pi_dram_addr, pi_cart_addr, si_dram_addr;
    uint32_t mi_mask, sp_status, sp_pc;
    uint32_t dpc_status, dpc_start, dpc_end, dpc_current;
    uint32_t vi[14];
    uint32_t ai_dacrate;        /**< How fast the sound plays, or 0 if there was none */
    uint32_t sound_left[2];     /**< Bytes in the two buffers of the sound chip */
    uint32_t sound_interrupt;   /**< Not 0: the game hasn't seen it yet */
    uint32_t tlb[32][4];        /**< PageMask, EntryHi, EntryLo0, EntryLo1 */
    uint64_t registers[32];     /**< As entry.S saves them */
    uint64_t t0, t1, t2;
    uint64_t fpu[32];

    state_checksum_t header;    /**< Everything before it */
} state_header_t;

_Static_assert(sizeof(state_header_t) <= STATE_HEADER_SIZE - 0x200, "The header is too large, see SILENCE in state.c");
_Static_assert(STATE_CART_ADDRESS + STATE_SIZE <= STATE_CART_END, "The state is too large");

/** @brief Add words to a checksum. Start with { 0, 0 }. */
static inline void state_checksum_add (state_checksum_t *checksum, const uint32_t *words, size_t size) {
    uint32_t sum = checksum->sum, sum_of_sums = checksum->sum_of_sums;
    for (const uint32_t *end = words + (size / sizeof(uint32_t)); words < end; words++) {
        sum += *words + 1;      // Notices missing zeros too
        sum_of_sums += sum;
    }
    checksum->sum = sum;
    checksum->sum_of_sums = sum_of_sums;
}

static inline state_checksum_t state_header_checksum (const state_header_t *header) {
    state_checksum_t checksum = { 0, 0 };
    state_checksum_add(&checksum, (const uint32_t *) (header), offsetof(state_header_t, header));
    return checksum;
}

static inline int state_checksum_is_same (state_checksum_t a, state_checksum_t b) {
    return (a.sum == b.sum) && (a.sum_of_sums == b.sum_of_sums);
}

#endif // SUSPEND_STATE_FORMAT_H__
