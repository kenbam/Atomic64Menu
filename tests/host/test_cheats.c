#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define debugf(...)
#define data_cache_hit_writeback(address, size)
#define inst_cache_hit_invalidate(address, size)
#define io_read(address) (0)

#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "boot/cheats.c"

uint32_t cheat_patcher[1], cheat_patcher_end[1], cheat_stub_params[1], cheat_stub[1], cheat_stub_end[1];

uint8_t cic_get_seed (cic_type_t cic_type) {
    return 0x85;
}

#define MEMORY_SIZE (0x800000)

static const writable_t all_memory = { .end = MEMORY_SIZE, .engine = MEMORY_SIZE, .engine_end = MEMORY_SIZE };
static const writable_t *writable = &all_memory;

static uint8_t engine_memory[MEMORY_SIZE];
static uint8_t model_memory[MEMORY_SIZE];
static uint32_t program[0x4000];

static uint8_t *at (uint8_t *memory, uint32_t address) {
    uint32_t segment = address & 0xFF800000;
    assert(segment == 0x80000000 || segment == 0xA0000000);
    return &memory[address & (MEMORY_SIZE - 1)];
}

/** Runs the few instructions the cheats are made of. */
static void run (const uint32_t *code, const uint32_t *end) {
    uint32_t reg[32] = {0};
    const uint32_t *pc = code;
    const uint32_t *branch = NULL;

    while (pc < end) {
        uint32_t op = *pc >> 26;
        uint32_t rs = (*pc >> 21) & 31, rt = (*pc >> 16) & 31;
        uint32_t address = reg[rs] + (int16_t)(*pc);
        const uint32_t *next = branch ? branch : pc + 1;
        const uint32_t *target = pc + 1 + (int16_t)(*pc);
        bool in_delay_slot = branch != NULL;
        branch = NULL;

        // Only $k0 and $k1 belong to the engine
        assert(op == OP_BEQ || op == OP_BNE || op == OP_SB || op == OP_SH || rt == REG_K0 || rt == REG_K1);

        switch (op) {
            case OP_LUI: reg[rt] = *pc << 16; break;
            case OP_ORI: reg[rt] = reg[rs] | (*pc & 0xFFFF); break;
            case OP_LBU: reg[rt] = *at(engine_memory, address); break;
            case OP_LHU:
                assert((address & 1) == 0);
                reg[rt] = (at(engine_memory, address)[0] << 8) | at(engine_memory, address)[1];
                break;
            case OP_SB: *at(engine_memory, address) = reg[rt]; break;
            case OP_SH:
                assert((address & 1) == 0);
                at(engine_memory, address)[0] = reg[rt] >> 8;
                at(engine_memory, address)[1] = reg[rt];
                break;
            case OP_BEQ:
            case OP_BNE:
                assert(!in_delay_slot && target <= end);
                if ((reg[rs] == reg[rt]) == (op == OP_BEQ)) {
                    branch = target;
                }
                break;
            default: assert(!"unknown instruction");
        }
        pc = next;
    }
    assert(pc == end && !branch);
}

/** What the codes mean, without looking at how they are run. */
static void model (const uint32_t *codes) {
    while (codes[0] || codes[1]) {
        bool active = true;
        int conditions = 0;
        int count = 1, step = 0, increment = 0;

        while (codes[0] >> 26 == 0xD0 >> 2) {
            uint8_t *p = at(model_memory, 0x80000000 | (codes[0] & 0x7FFFFF));
            bool wide = codes[0] & (1 << 24), differs = codes[0] & (1 << 25);
            active &= !(codes[0] & 0x800000);
            uint32_t now = wide ? ((p[0] << 8) | p[1]) : p[0];
            bool equal = now == (codes[1] & (wide ? 0xFFFF : 0xFF));
            active &= equal != differs;
            active &= !(wide && differs && (codes[0] & 1));
            active &= ++conditions <= 8;
            codes += 2;
        }
        if (codes[0] >> 24 == 0x50) {
            count = (codes[0] >> 8) & 0xFF;
            step = codes[0] & 0xFF;
            increment = codes[1] & 0xFFFF;
            codes += 2;
        }
        if (codes[0] == 0 && codes[1] == 0) {
            break;
        }
        uint32_t type = codes[0] >> 24;
        if (active && (type == 0x80 || type == 0x81 || type == 0xA0 || type == 0xA1)) {
            uint32_t address = codes[0] & 0xFFFFFF, value = codes[1];
            for (int i = 0; i < count; i++) {
                uint32_t start = address + i * step, last = start + (type & 1);
                bool low = writable->behind_vectors && ((start >= 0x10 && last < 0x80) || (start >= 0x90 && last < 0x100));
                if (low) {
                    continue;
                }
                if (start < 0x300 || last >= writable->end || (last >= writable->engine && start < writable->engine_end)) {
                    count = 0;
                }
            }
            for (int i = 0; i < count; i++, address += step, value += increment) {
                if (type & 1) {
                    model_memory[address] = value >> 8;
                    model_memory[address + 1] = value;
                } else {
                    model_memory[address] = value;
                }
            }
        }
        codes += 2;
    }
}

static size_t run_and_compare (const uint32_t *codes) {
    code_t code = { .next = program, .end = program + 0x4000 };
    const uint32_t *list = codes;
    cheat_t cheat;
    while (cheats_get_next(&list, &cheat)) {
        emit_cheat(&code, writable, cheat, &list);
    }
    memcpy(model_memory, engine_memory, sizeof(model_memory));
    run(program, code.next);
    model(codes);
    assert(memcmp(engine_memory, model_memory, sizeof(model_memory)) == 0);
    return code.next - program;
}

static void test_known_codes (void) {
    memset(engine_memory, 0, sizeof(engine_memory));

    // 16 bits at an odd address, also across the point where the upper half of the address changes
    run_and_compare((uint32_t[]) { 0x811643A3, 0xABCD, 0x80100000, 0x12, 0x81107FFF, 0x3456, 0, 0 });
    assert(engine_memory[0x1643A3] == 0xAB && engine_memory[0x1643A4] == 0xCD);
    assert(engine_memory[0x107FFF] == 0x34 && engine_memory[0x108000] == 0x56);

    // Two conditions, only one of them true
    run_and_compare((uint32_t[]) { 0xD0100000, 0x12, 0xD0100001, 0x99, 0x80200000, 0x77, 0, 0 });
    assert(engine_memory[0x200000] == 0);
    run_and_compare((uint32_t[]) { 0xD0100000, 0x12, 0xD2100001, 0x99, 0x80200000, 0x77, 0, 0 });
    assert(engine_memory[0x200000] == 0x77);

    // A condition applies to all of a repeater, and a button code after it doesn't leak into the next one
    run_and_compare((uint32_t[]) { 0xD0100000, 0x13, 0x50000402, 1, 0x80300000, 5, 0x50000402, 1, 0x80400000, 5, 0, 0 });
    assert(engine_memory[0x300000] == 0 && engine_memory[0x400006] == 8);
    assert(run_and_compare((uint32_t[]) { 0xD0100000, 0x12, 0x88200000, 1, 0, 0 }) == 0);

    // The engine lives behind the vectors, enabler codes may not write there
    assert(run_and_compare((uint32_t[]) { 0x81000204, 0x3C1A, 0x80000180, 1, 0xA10002FE, 5, 0, 0 }) == 0);

    // Lists that end in the middle of a cheat
    assert(run_and_compare((uint32_t[]) { 0xD0100000, 0x12, 0, 0 }) == 0);
    assert(run_and_compare((uint32_t[]) { 0x50000402, 1, 0, 0 }) == 0);
}

/** What the game doesn't see, and the memory of the engine, are left alone. */
static void test_limits (void) {
    writable_t usual = get_writable(NULL);
    writable = &usual;
    assert(run_and_compare((uint32_t[]) { 0x817FFFFF, 1, 0xA17C5C00, 1, 0x80900000, 1, 0x81FFFFFF, 1, 0, 0 }) == 0);
    assert(run_and_compare((uint32_t[]) { 0xD0900000, 0, 0x80100000, 1, 0, 0 }) == 0);
    // Some have a short one behind the first two vectors, and nothing else there
    assert(run_and_compare((uint32_t[]) { 0x81000054, 0x3C08, 0x80000010, 1, 0x8100007E, 1, 0x80000090, 1, 0x810000FE, 1, 0, 0 }) == 15);
    assert(run_and_compare((uint32_t[]) { 0x8000000F, 1, 0x8100007F, 1, 0x8100008F, 1, 0x810000FF, 1, 0x80000100, 1, 0x80000000, 1, 0x80000110, 1, 0, 0 }) == 0);
    writable_t boot = get_boot_writable(NULL);
    assert(!can_write(&boot, 0xF0, 0x80000060) && can_write(&boot, 0xF0, 0x80000300));
    // Many cheats have a routine above the 4 MB that the game sees
    assert(run_and_compare((uint32_t[]) { 0x81400000, 0x3C08, 0x807FFFFF, 1, 0, 0 }) == 6);
    // Nothing of a repeater that runs over the end
    assert(run_and_compare((uint32_t[]) { 0x50000401, 0, 0x807FFFFE, 1, 0, 0 }) == 0);
    // A condition without a write would have the jump at the end of the engine in its delay slot
    assert(run_and_compare((uint32_t[]) { 0xD01451FD, 0x20, 0x81FFFFFF, 0x4398, 0, 0 }) == 0);
    assert(run_and_compare((uint32_t[]) { 0xD01451FD, 0x20, 0x81696A78, 0x4398, 0, 0 }) == 7);

    static const writable_t inside = { .end = MEMORY_SIZE, .engine = 0x5FAE00, .engine_end = 0x5FB000 };
    writable = &inside;
    assert(run_and_compare((uint32_t[]) { 0x805FAE00, 1, 0x815FADFF, 1, 0x805FAFFF, 1, 0, 0 }) == 0);
    assert(run_and_compare((uint32_t[]) { 0x805FADFF, 1, 0x805FB000, 1, 0, 0 }) == 6);
    writable = &all_memory;
}

#define SIZE(...) cheats_get_size((uint32_t[]) { __VA_ARGS__, 0, 0 }, "NSME")

/** With one code that can't be done, none of the cheat runs. */
static void test_size (void) {
    assert(SIZE(0x81400000, 0x3C08, 0x81100000, 0x0810, 0xF1100000, 1, 0x20000000, 0) == 24);
    assert(SIZE(0xD0100000, 1, 0x50000402, 0, 0x807C5BF9, 1, 0x807D5C00, 1) == 16 + 4 * 12 + 12);
    assert(SIZE(0x81100001, 0x0810, 0xD1100001, 1, 0x80100000, 1) == 24 + 32 + 12);
    assert(SIZE(0xF0100000, 1) == 0);
    assert(SIZE(0x81100000, 0x0810, 0x807C5C00, 1) == -1);
    assert(SIZE(0x81100000, 0x0810, 0x50000402, 0, 0x807C5BFA, 1) == -1);
    assert(SIZE(0x80000180, 1) == -1 && SIZE(0x817FFFFF, 1) == -1);
    assert(SIZE(0xF0700000, 1) == -1 && SIZE(0x80700000, 1) == 12);
    assert(SIZE(0xD3100001, 1, 0x80100000, 1) == -1);
    // The write would run without its condition or its repetitions, or not at all
    assert(SIZE(0x50000402, 0, 0xD0100000, 1, 0x80100000, 1) == -1);
    assert(SIZE(0xD0100000, 1, 0xF0100000, 1, 0x80100000, 1) == -1);
    assert(SIZE(0x81100000, 1, 0xB0100000, 1) == -1 && SIZE(0x81100000, 1, 0x90100000, 1) == -1 && SIZE(0x81100000, 1, 0xE0100000, 1) == -1);
    assert(SIZE(0x50000002, 0, 0x80100000, 1) == -1 && SIZE(0x50000402, 0, 0x50000402, 0, 0x80100000, 1) == -1);
    assert(SIZE(0x9011A723, 0x0C) == -1 && SIZE(0x20000000, 0) == -1 && SIZE(0x81100000, 1, 0xD0100000, 1) == -1);

    // The largest cheat: 8 conditions and 255 repetitions, with 16 bits at odd addresses
    uint32_t largest[] = {
        0xD1100001, 1, 0xD1100001, 1, 0xD1100001, 1, 0xD1100001, 1, 0xD1100001, 1, 0xD1100001, 1, 0xD1100001, 1, 0xD1100001, 1,
        0x5000FF02, 1, 0x81200001, 1, 0, 0
    };
    assert(cheats_get_size(largest, "NSME") == (8 * 8 + 255 * 6) * 4);
    assert(cheats_get_size(largest, "NDOE") == -1);
}

/** The size says exactly what fits. */
static void test_space (void) {
    static const char *const codes[] = { "NSME", "NDOE", "NPDP", "NZSE", "CZLJ" };
    for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        const special_game_t *game = cheats_find_special_game(get_game_id(codes[i]));
        assert((game != NULL) == (i > 0));
        size_t engine_size = game ? game->size : CHEATS_MAX_ENGINE_SIZE;
        size_t writes = cheats_get_space(codes[i]) / 12;
        code_t code = { .next = program, .end = program + engine_size / 4 - ENGINE_TAIL };
        emit(&code, CHEAT_ENGINE_MARK);
        const uint32_t end[] = { 0, 0 };
        const uint32_t *list = end;
        cheat_t cheat = { .type = 0x80, .address = 0x80100000, .value = 1 };
        for (size_t j = 0; j < writes; j++) {
            assert(emit_cheat(&code, writable, cheat, &list));
        }
        assert(!emit_cheat(&code, writable, cheat, &list));
    }
}

static void test_random_codes (void) {
    static const uint8_t types[] = {
        0x80, 0x81, 0x80, 0x81, 0xA0, 0xA1, 0xD0, 0xD1, 0xD2, 0xD3, 0xD0, 0xD1, 0x50, 0x88, 0x89, 0x58, 0xB0, 0x00,
    };
    srand(1);
    for (int round = 0; round < 3000; round++) {
        uint32_t codes[66] = {0};
        int count = 1 + rand() % 32;
        for (int i = 0; i < count; i++) {
            uint8_t type = types[rand() % sizeof(types)];
            uint32_t address = 0x100000 + 0x7FF0 + rand() % 32;
            if (type == 0x50) {
                address = ((rand() % 6) << 8) | (rand() % 5);
            }
            codes[i * 2] = ((uint32_t)(type) << 24) | address;
            codes[i * 2 + 1] = (rand() % 3) ? rand() % 2 : rand() & 0xFFFF;
        }
        for (int i = 0; i < 64; i++) {
            engine_memory[0x107FF0 + i] = rand() % 2;
        }
        run_and_compare(codes);
    }
}

/** Cheats that don't fit are left out as a whole. */
static void test_no_space (void) {
    for (int space = 0; space < 40; space++) {
        code_t code = { .next = program, .end = program + space };
        const uint32_t codes[] = { 0xD0100000, 1, 0x50000302, 0, 0x81100001, 2, 0x80100000, 3, 0, 0 };
        const uint32_t *list = codes;
        cheat_t cheat;
        while (cheats_get_next(&list, &cheat)) {
            emit_cheat(&code, writable, cheat, &list);
        }
        size_t size = code.next - program;
        assert(size == 0 || size == 3 || size == 22 || size == 25);
        assert(size < (size_t)space || size == 0);
        run(program, code.next);
    }
}

int main (void) {
    test_known_codes();
    test_limits();
    test_size();
    test_space();
    test_random_codes();
    test_no_space();
    return 0;
}
