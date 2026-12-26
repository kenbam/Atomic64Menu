/**
 * @file cheats.c
 * @brief Cheat Engine Implementation
 * @ingroup boot
 */

#include <libdragon.h>
#include "boot_io.h"
#include "cheat_engine.h"
#include "cheats.h"
#include "vr4300_asm.h"

// The vector and the engine have to be within the same 256 MiB for a jump
#define ENGINE_ADDRESS_DEFAULT (0x807C5C00)
// The exception vectors and the code of the engine behind them
#define VECTORS_END (0x80000300)
#define MEMORY_SIZE_NO_EXPANSION_PAK (0x400000)
#define MEMORY_SIZE_EXPANSION_PAK (0x800000)

#define MAX_PATCHER_CODE (1024)
#define MAX_BOOT_WRITES (1024)
#define MAX_CONDITIONS (8)
// Words for a single cheat: up to 8 per condition, and 6 for each of 255 repetitions
#define MAX_CHEAT_CODE ((MAX_CONDITIONS * 8) + (255 * 6) + 1)

// The jump to the game's exception handler, its delay slot, and the end mark
#define ENGINE_TAIL (3)

/** @brief Cheat structure */
typedef struct {
    uint8_t type; /**< Cheat type */
    uint32_t address; /**< Cheat address */
    uint16_t value; /**< Cheat value */
} cheat_t;

/** @brief Special cheat types enumeration */
typedef enum {
    SPECIAL_CLEAR_MEMORY = 0x20, /**< Clear memory between 0x80000200-0x80000300 on boot */
    SPECIAL_SECONDARY_EXCEPTION_HANDLER = 0xCC, /**< Use alternate exception handler, not needed here */
    SPECIAL_SET_ENTRYPOINT_ADDR = 0xDE, /**< Set boot entrypoint address, not needed here */
    SPECIAL_DISABLE_EXPANSION_PAK = 0xEE, /**< Disable Expansion Pak, not needed here */
    SPECIAL_WRITE_BYTE_ON_BOOT = 0xF0, /**< Write byte on boot */
    SPECIAL_WRITE_SHORT_ON_BOOT = 0xF1, /**< Write short on boot */
    SPECIAL_SET_STORE_LOCATION = 0xFF, /**< Set engine location, not needed here. Lists have that of a real GameShark, in the vectors */
} cheat_type_special_t;

/** @brief Instructions written so far, with room for more */
typedef struct {
    uint32_t *next;
    uint32_t *end;
} code_t;

/** @brief Memory that cheats may write to, without the vectors and the cheat engine. Offsets from 0x80000000. */
typedef struct {
    bool behind_vectors;    /**< Some cheats put a small routine behind the first two vectors, which are 16 bytes long */
    uint32_t end;
    uint32_t engine;
    uint32_t engine_end;
} writable_t;

/** @brief What the cheats become */
typedef struct {
    code_t code;
    writable_t writable;
    writable_t boot_writable;
    cheat_boot_write_t *boot_write;
    cheat_boot_write_t *boot_write_end;
} program_t;

#define IS_WIDTH_16(t) ((t) & (1 << 0))
#define IS_CONDITION_NOT_EQUAL(t) ((t) & (1 << 1))

#define IS_TYPE_REPEATER(t) ((t) == 0x50)
// 88, 89, A8 and A9 need the button on a GameShark
#define IS_TYPE_WRITE(t) (((t) & 0xD8) == 0x80)
#define IS_TYPE_CONDITIONAL(t) (((t) & 0xFC) == 0xD0)

#define X106_XOR_CONSTANT (0x0260BCD5)
#define X106_ENC_START (0x13C)

/**
 * @brief Get the XOR value for a given offset in the CIC x106 encrypted area.
 *
 * Calls to this function ought to always be reduced to constants.
 *
 * @param seed The IPL3 checksum seed (should always be 0x85 for x106; see cic_get_seed()).
 * @param offset The offset in the encrypted area to calculate for.
 * @return the calculated XOR value.
 */
__attribute__((always_inline))
static inline uint32_t cheats_calc_x106_xor(uint8_t seed, uint8_t offset) {
    uint32_t val = X106_XOR_CONSTANT * seed + 1;
    #pragma GCC unroll 256
    for (uint8_t i = 0; i < offset; i++) {
        val *= X106_XOR_CONSTANT;
    }
    return val;
}

/**
 * @brief Make the IPL3 jump to the cheat patcher when it would start the game.
 *
 * @param cic_type The CIC type.
 * @param target Where the IPL3 should jump to.
 * @return true if patched, false for an IPL3 that isn't known.
 */
static bool cheats_patch_ipl3 (cic_type_t cic_type, uint32_t target) {
    uint32_t patch_offset = 0;
    uint32_t jump = I_J(target);
    uint32_t xor = 0;

    io32_t *ipl3 = SP_MEM->DMEM;

    switch (cic_type) {
        case CIC_5101:
        case CIC_6101: patch_offset = 476; break;
        case CIC_7102: patch_offset = 466; break;
        case CIC_x102: patch_offset = 475; break;
        case CIC_x103: patch_offset = 472; break;
        case CIC_x105: patch_offset = 499; break;
        case CIC_x106: patch_offset = 488; break;
        default: return false;
    }

    if (cic_type == CIC_x106) {
        // NOTE: CIC x106 IPL3 is partially scrambled
        xor = cheats_calc_x106_xor(cic_get_seed(CIC_x106), patch_offset - X106_ENC_START);
    }

    // NOTE: Libdragon IPL3 could be brute-force signed with any retail CIC seed
    //       and checksum, and we support only retail libultra IPL3
    if ((cpu_io_read(&ipl3[patch_offset]) ^ xor) != I_JR(REG_T1)) {
        return false;
    }

    if (cic_type == CIC_x105) {
        // NOTE: This disables game code checksum verification
        cpu_io_write(&ipl3[486], I_NOP());
    }

    cpu_io_write(&ipl3[patch_offset], jump ^ xor);

    return true;
}

/**
 * @brief Get the next code from the cheat list.
 *
 * @param list Position in the cheat list, moved to the next code.
 * @param cheat The code.
 * @return false at the end of the list.
 */
static bool cheats_get_next (const uint32_t **list, cheat_t *cheat) {
    uint32_t address = (*list)[0];
    uint32_t value = (*list)[1];

    if ((address == 0) && (value == 0)) {
        return false;
    }

    (*list) += 2;

    cheat->type = (address >> 24);
    cheat->address = (address & 0x00FFFFFF) | 0x80000000;
    cheat->value = value;

    if ((cheat->type & 0xF0) == 0xA0) {
        cheat->address |= 0xA0000000;
    }

    return true;
}

/** @brief Games that don't work with the usual settings. */
typedef struct {
    uint32_t id;
    bool expansion_pak;     /**< Needs the Expansion Pak, so it has to see all of the memory */
    uint32_t address;       /**< Memory the game leaves alone */
    uint32_t size;          /**< In bytes. No more than the spare copy if the game clears all memory */
} special_game_t;

// The addresses for Donkey Kong 64 and Perfect Dark are those of the official enabler codes
static const special_game_t special_games[] = {
    { 0x4E444F, true, 0x805FAE00, CHEATS_MAX_ENGINE_SIZE_DK64 },        // NDO: Donkey Kong 64
    { 0x4E5044, true, 0x8075C000, CHEATS_MAX_ENGINE_SIZE_PD },          // NPD: Perfect Dark
    { 0x4E5A53, true, ENGINE_ADDRESS_DEFAULT, CHEATS_MAX_SPARE_SIZE },  // NZS: Majora's Mask
    { 0x4E4450, true, ENGINE_ADDRESS_DEFAULT, CHEATS_MAX_SPARE_SIZE },  // NDP: Dinosaur Planet
    { 0x435A4C, false, ENGINE_ADDRESS_DEFAULT, CHEATS_MAX_SPARE_SIZE }, // CZL: Ocarina of Time
};

/** @brief The first three characters of the game code, without the region. */
static uint32_t get_game_id (const char game_code[4]) {
    return ((uint8_t)(game_code[0]) << 16) | ((uint8_t)(game_code[1]) << 8) | (uint8_t)(game_code[2]);
}

static uint32_t read_game_id (void) {
    // It starts at the last byte of a word
    return ((io_read((uint32_t)(&ROM_CART[14])) & 0xFF) << 16) | (io_read((uint32_t)(&ROM_CART[15])) >> 16);
}

static const special_game_t *cheats_find_special_game (uint32_t id) {
    for (size_t i = 0; i < sizeof(special_games) / sizeof(special_games[0]); i++) {
        if (special_games[i].id == id) {
            return &special_games[i];
        }
    }
    return NULL;
}

static bool can_write (const writable_t *writable, uint8_t type, uint32_t address) {
    uint32_t start = address & 0x1FFFFFFF;
    uint32_t end = start + (IS_WIDTH_16(type) ? 2 : 1);
    if (start < (VECTORS_END & 0x1FFFFFFF)) {
        return writable->behind_vectors && (((start >= 0x10) && (end <= 0x80)) || ((start >= 0x90) && (end <= 0x100)));
    }
    return (end <= writable->end) && ((end <= writable->engine) || (start >= writable->engine_end));
}

/** @brief Where codes can write in this game. Some put a routine above the 4 MB that it sees. */
static writable_t get_writable (const special_game_t *game) {
    uint32_t engine = (game ? game->address : ENGINE_ADDRESS_DEFAULT) & 0x1FFFFFFF;
    uint32_t size = game ? game->size : CHEATS_MAX_ENGINE_SIZE;
    return (writable_t) { .behind_vectors = true, .end = MEMORY_SIZE_EXPANSION_PAK, .engine = engine, .engine_end = engine + size };
}

/** @brief The patcher does the boot writes, and is not done with itself yet. */
static writable_t get_boot_writable (const special_game_t *game) {
    writable_t writable = get_writable(game);
    writable.behind_vectors = false;    // The IPL3 left data there that some games check at the start
    writable.end = CHEAT_PATCHER_ADDRESS & 0x1FFFFFFF;
    return writable;
}

/** @brief Whether emit_condition() can compare this. */
static bool can_compare (const cheat_t *condition) {
    bool odd = IS_WIDTH_16(condition->type) && (condition->address & 1);
    return ((condition->address & 0x00FFFFFF) < MEMORY_SIZE_EXPANSION_PAK) && !(odd && IS_CONDITION_NOT_EQUAL(condition->type));
}

/** @brief Check every write, with its repetitions. */
static bool can_write_all (const writable_t *writable, const cheat_t *cheat, int count, int step) {
    for (int i = 0; i < count; i++) {
        if (!can_write(writable, cheat->type, cheat->address + i * step)) {
            return false;
        }
    }
    return true;
}

static void emit (code_t *code, uint32_t instruction) {
    if (code->next < code->end) {
        *(code->next++) = instruction;
    }
}

/** @brief Write a value to memory. The first instruction only loads $k0. */
static void emit_write (code_t *code, uint8_t type, uint32_t address, uint16_t value) {
    emit(code, I_LUI(REG_K0, A_BASE(address)));
    if (IS_WIDTH_16(type) && (address & 1)) {
        // A halfword store to an odd address would crash the game
        emit(code, I_ORI(REG_K1, REG_ZERO, value >> 8));
        emit(code, I_SB(REG_K1, A_OFFSET(address), REG_K0));
        address += 1;
        emit(code, I_LUI(REG_K0, A_BASE(address)));
        emit(code, I_ORI(REG_K1, REG_ZERO, value & 0xFF));
        emit(code, I_SB(REG_K1, A_OFFSET(address), REG_K0));
    } else if (IS_WIDTH_16(type)) {
        emit(code, I_ORI(REG_K1, REG_ZERO, value));
        emit(code, I_SH(REG_K1, A_OFFSET(address), REG_K0));
    } else {
        emit(code, I_ORI(REG_K1, REG_ZERO, value & 0xFF));
        emit(code, I_SB(REG_K1, A_OFFSET(address), REG_K0));
    }
}

/** @brief Continue only if memory has a value. Adds the branches that have to skip the cheat to the list. */
static void emit_condition (code_t *code, const cheat_t *condition, uint32_t **branches, int *count) {
    bool halfword = IS_WIDTH_16(condition->type);
    bool bytes = !halfword || (condition->address & 1);
    int parts = (halfword && bytes) ? 2 : 1;

    for (int i = 0; i < parts; i++) {
        uint32_t address = condition->address + i;
        uint16_t value = (halfword && bytes && i == 0) ? (condition->value >> 8) : condition->value;

        emit(code, I_LUI(REG_K0, A_BASE(address)));
        emit(code, bytes ? I_LBU(REG_K0, A_OFFSET(address), REG_K0) : I_LHU(REG_K0, A_OFFSET(address), REG_K0));
        emit(code, I_ORI(REG_K1, REG_ZERO, bytes ? (value & 0xFF) : value));
        branches[(*count)++] = code->next;
        emit(code, IS_CONDITION_NOT_EQUAL(condition->type) ? I_BEQ(REG_K0, REG_K1, 0) : I_BNE(REG_K0, REG_K1, 0));
    }
}

/**
 * @brief Write the code for one cheat: conditions, an optional repeater, and what to write.
 *
 * @param code Where to write the code.
 * @param writable What the cheat may write to. With a write to another place, all of it is skipped.
 * @param cheat The first code of the cheat.
 * @param list Position in the cheat list, moved behind the cheat.
 * @return true if all of the cheat is in the code. Otherwise nothing is.
 */
static bool emit_cheat (code_t *code, const writable_t *writable, cheat_t cheat, const uint32_t **list) {
    uint32_t *start = code->next;
    uint32_t *branches[MAX_CONDITIONS * 2];
    int branch_count = 0;
    int conditions = 0;
    bool supported = true;
    int count = 1;
    int step = 0;
    uint16_t increment = 0;

    // Conditions apply to the next code only, so several in a row all have to be true
    while (IS_TYPE_CONDITIONAL(cheat.type)) {
        if ((conditions == MAX_CONDITIONS) || !can_compare(&cheat)) {
            supported = false;
        } else {
            emit_condition(code, &cheat, branches, &branch_count);
            conditions += 1;
        }
        if (!cheats_get_next(list, &cheat)) {
            supported = false;
            break;
        }
    }

    if (IS_TYPE_REPEATER(cheat.type)) {
        count = (cheat.address >> 8) & 0xFF;
        step = cheat.address & 0xFF;
        increment = cheat.value;
        if (!cheats_get_next(list, &cheat)) {
            supported = false;
        }
    }

    if (supported && (count > 0) && IS_TYPE_WRITE(cheat.type) && can_write_all(writable, &cheat, count, step)) {
        for (int i = 0; i < count; i++) {
            emit_write(code, cheat.type, cheat.address, cheat.value);
            cheat.address += step;
            cheat.value += increment;
        }
    } else {
        code->next = start;
    }

    if (code->next == code->end) {
        debugf("Cheats: no space left, code skipped\n");
        code->next = start;
    }

    if (code->next == start) {
        return false;
    }

    // The delay slots run the first instruction of what follows, which only loads $k0
    for (int i = 0; i < branch_count; i++) {
        *branches[i] |= (code->next - branches[i] - 1) & 0xFFFF;
    }
    return true;
}

/** @brief Add one cheat to the engine, or to the writes that happen before the game starts. Returns false if it can't run. */
static bool add_cheat (program_t *program, cheat_t cheat, const uint32_t **list) {
    switch (cheat.type) {
        case SPECIAL_WRITE_SHORT_ON_BOOT:
            if (!can_write(&program->boot_writable, cheat.type, cheat.address) || (program->boot_write + 1 >= program->boot_write_end)) {
                return false;
            }
            *program->boot_write++ = (cheat_boot_write_t) { .address = cheat.address, .value = cheat.value >> 8 };
            *program->boot_write++ = (cheat_boot_write_t) { .address = cheat.address + 1, .value = cheat.value };
            return true;

        case SPECIAL_WRITE_BYTE_ON_BOOT:
            if (!can_write(&program->boot_writable, cheat.type, cheat.address) || (program->boot_write >= program->boot_write_end)) {
                return false;
            }
            *program->boot_write++ = (cheat_boot_write_t) { .address = cheat.address, .value = cheat.value };
            return true;

        case SPECIAL_CLEAR_MEMORY:
        case SPECIAL_SECONDARY_EXCEPTION_HANDLER:
        case SPECIAL_SET_ENTRYPOINT_ADDR:
        case SPECIAL_DISABLE_EXPANSION_PAK:
        case SPECIAL_SET_STORE_LOCATION:
            return true;

        default:
            return emit_cheat(&program->code, &program->writable, cheat, list);
    }
}

size_t cheats_get_space (const char game_code[4]) {
    const special_game_t *game = cheats_find_special_game(get_game_id(game_code));
    // The mark at the start takes a word too, and emit() never fills the last one
    return (game ? game->size : CHEATS_MAX_ENGINE_SIZE) - ((ENGINE_TAIL + 2) * sizeof(uint32_t));
}

int cheats_get_size (const uint32_t *codes, const char game_code[4]) {
    uint32_t words[MAX_CHEAT_CODE];
    cheat_boot_write_t boot_writes[2];
    const special_game_t *game = cheats_find_special_game(get_game_id(game_code));
    program_t program = {
        .writable = get_writable(game),
        .boot_writable = get_boot_writable(game),
        .boot_write_end = boot_writes + 2,
    };
    size_t size = 0;
    bool does_something = false;

    cheat_t cheat;
    while (cheats_get_next(&codes, &cheat)) {
        program.code = (code_t) { .next = words, .end = words + MAX_CHEAT_CODE };
        program.boot_write = boot_writes;
        if (!add_cheat(&program, cheat, &codes)) {
            return -1;
        }
        size += (program.code.next - words) * sizeof(uint32_t);
        does_something = does_something || (program.code.next != words) || (program.boot_write != boot_writes);
    }
    return (does_something && (size <= cheats_get_space(game_code))) ? (int)(size) : -1;
}

static void copy_code (code_t *code, const uint32_t *start, const uint32_t *end) {
    while (start < end) {
        emit(code, *start++);
    }
}

bool cheats_install (cic_type_t cic_type, uint32_t *cheat_list) {
    if (!cheat_list || (cheat_list[0] == 0 && cheat_list[1] == 0)) {
        return false;
    }

    // The list may be in the part of the heap that is overwritten below
    uint32_t cheats[(CHEATS_MAX_CODES + 1) * 2];
    size_t count = 0;
    while ((count < CHEATS_MAX_CODES) && (cheat_list[count * 2] || cheat_list[count * 2 + 1])) {
        cheats[count * 2] = cheat_list[count * 2];
        cheats[count * 2 + 1] = cheat_list[count * 2 + 1];
        count += 1;
    }
    cheats[count * 2] = 0;
    cheats[count * 2 + 1] = 0;

    if (!cheats_patch_ipl3(cic_type, CHEAT_PATCHER_ADDRESS)) {
        debugf("Cheats: this game has an unknown IPL3\n");
        return false;
    }

    uint32_t *patcher = (uint32_t *)(CHEAT_PATCHER_ADDRESS);
    code_t code = { .next = patcher, .end = patcher + MAX_PATCHER_CODE };
    copy_code(&code, cheat_patcher, cheat_patcher_end);

    cheat_patcher_params_t *params = (cheat_patcher_params_t *)(code.next);
    cheat_boot_write_t *boot_writes = (cheat_boot_write_t *)(params + 1);

    // Games without use for the Expansion Pak ignore it. Others see 4 MiB, so they keep away from the
    // engine at the top of the memory. This is what the EE code of a GameShark does.
    const special_game_t *game = cheats_find_special_game(read_game_id());
    bool expansion_pak = game && game->expansion_pak;
    uint32_t engine_address = game ? game->address : ENGINE_ADDRESS_DEFAULT;
    uint32_t engine_max_size = game ? game->size : CHEATS_MAX_ENGINE_SIZE;

    uint32_t *engine = (uint32_t *)(CHEAT_ENGINE_SOURCE);
    program_t program = {
        .code = { .next = engine, .end = engine + ((engine_max_size / sizeof(uint32_t)) - ENGINE_TAIL) },
        .writable = get_writable(game),
        .boot_writable = get_boot_writable(game),
        .boot_write = boot_writes,
        .boot_write_end = boot_writes + MAX_BOOT_WRITES,
    };
    emit(&program.code, CHEAT_ENGINE_MARK);

    const uint32_t *list = cheats;
    cheat_t cheat;

    while (cheats_get_next(&list, &cheat)) {
        add_cheat(&program, cheat, &list);
    }

    program.boot_write->address = 0;

    code = program.code;
    code.end += ENGINE_TAIL;
    emit(&code, I_J(CHEAT_MOVED_VECTOR));
    emit(&code, I_NOP());
    emit(&code, ~(CHEAT_ENGINE_MARK));

    uint32_t engine_size = (uint32_t)(code.next) - (uint32_t)(engine);
    uint32_t sum = 0;
    for (uint32_t *word = engine; word < code.next; word++) {
        sum += *word;
    }
    bool spare = (engine_size <= CHEATS_MAX_SPARE_SIZE);

    params->memory_size = expansion_pak ? MEMORY_SIZE_EXPANSION_PAK : MEMORY_SIZE_NO_EXPANSION_PAK;
    params->engine_size = engine_size;
    params->spare_size = spare ? engine_size : 0;

    cheat_stub_params_t *stub = (cheat_stub_params_t *)(patcher + (cheat_stub_params - cheat_patcher));
    stub->engine_address = engine_address + sizeof(uint32_t);
    // Uncached, to notice writes that didn't go through the CPU
    stub->engine_last = (engine_address + engine_size - sizeof(uint32_t)) | 0x20000000;
    stub->spare_size = spare ? engine_size : sizeof(uint32_t);
    stub->spare_sum = sum;

    data_cache_hit_writeback(engine, engine_size);
    data_cache_hit_writeback(patcher, (uint32_t)(program.boot_write + 1) - (uint32_t)(patcher));
    inst_cache_hit_invalidate(patcher, (uint32_t)(program.boot_write + 1) - (uint32_t)(patcher));

    return true;
}
