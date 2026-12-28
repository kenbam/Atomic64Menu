/** Prints what the menu makes of every cheat in the cheat files, see compare.py. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

#define debugf(...)
#define inst_cache_hit_invalidate(address, size)
#define io_read(address) (*(volatile uint32_t *)(uintptr_t)(address))

#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "boot/boot_io.h"
#include "boot/cheat_engine.h"
// The address checks of the compiler need the memory from 0x7FFF8000. Only the offset counts for the cheats
#undef CHEAT_PATCHER_ADDRESS
#undef CHEAT_ENGINE_SOURCE
#define CHEAT_PATCHER_ADDRESS 0x60700000
#define CHEAT_ENGINE_SOURCE 0x60710000
#define cpu_io_read(address) (*(address))
#define cpu_io_write(address, value) (*(address) = (value))
#define cheat_t installer_cheat_t
#include "boot/cheats.c"
#undef cheat_t
#include "menu/cheat_list.h"

// The installer looks up two offsets in the assembly code
__asm__(".data\n.balign 4\n.globl cheat_patcher, cheat_stub, cheat_stub_params, cheat_stub_end, cheat_patcher_end\n"
        "cheat_patcher:\ncheat_stub:\n.long 0\ncheat_stub_params:\n.long 0, 0, 0, 0\ncheat_stub_end:\ncheat_patcher_end:\n.long 0\n.text\n");

static const char *const games[] = { "NSME", "NDOE", "NPDE", "NZSE", "NDPE", "CZLE" };
#define GAMES (sizeof(games) / sizeof(games[0]))

// The list of an older menu is the same for every game
#ifndef LIST_FOR_GAME
#define cheat_list_load(path, game_code, has_failed) cheat_list_load(path)
#elif !defined(LIST_CAN_FAIL)
#define cheat_list_load(path, game_code, has_failed) cheat_list_load(path, game_code)
#endif

uint8_t cic_get_seed (cic_type_t cic_type) {
    return 0x85;
}

static void map (uintptr_t address, size_t size) {
    if (mmap((void *)address, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)address) {
        perror("mmap");
        exit(1);
    }
}

static uint64_t hash (uint64_t value, const uint32_t *words, size_t count) {
    for (size_t i = 0; i < count; i++) {
        value = (value ^ words[i]) * 0x100000001B3;
    }
    return value;
}

/** Prints the size of the program, and a hash of it and of everything else that the installer sets. */
static void print_program (const char *game, uint32_t *codes) {
    ROM_CART[14] = game[0];
    ROM_CART[15] = ((uint32_t)game[1] << 24) | (game[2] << 16);
    SP_MEM->DMEM[476] = I_JR(REG_T1);
    printf("\t%s ", game);
    if (!codes || !cheats_install(CIC_6101, codes)) {
        printf("nothing");
        return;
    }
    const uint32_t *patcher = (const uint32_t *)CHEAT_PATCHER_ADDRESS;
    const cheat_patcher_params_t *params = (const cheat_patcher_params_t *)(patcher + (cheat_patcher_end - cheat_patcher));
    const cheat_boot_write_t *boot = (const cheat_boot_write_t *)(params + 1), *end = boot;
    while (end->address) {
        end++;
    }
    size_t words = params->engine_size / sizeof(uint32_t);
    uint64_t sum = hash(hash(0, patcher, (const uint32_t *)end - patcher), (const uint32_t *)CHEAT_ENGINE_SOURCE, words);
    printf("%u words, %u boot writes, %016llx", (unsigned)words, (unsigned)(end - boot), (unsigned long long)sum);
}

int main (int argc, char **argv) {
    map(SP_MEM_BASE, sizeof(sp_mem_t));
    map(ROM_CART_BASE, 0x1000);
    map(CHEAT_PATCHER_ADDRESS, 0x100000);
#ifdef LIST_HAS_NOTE
    if (argc > 1 && strcmp(argv[1], "--notes") == 0) {
        for (int i = 2; i < argc; i++) {
            cheat_list_t *list = cheat_list_load(argv[i], games[0], &(bool){ false });
            printf("%s\n", list && list->note ? list->note : "");
            cheat_list_free(list);
        }
        return 0;
    }
#endif
    for (int i = 1; i < argc; i++) {
        cheat_list_t *lists[GAMES];
        for (size_t k = 0; k < GAMES; k++) {
            lists[k] = cheat_list_load(argv[i], games[k], &(bool){ false });
            for (int j = 0; lists[k] && j < lists[k]->count; j++) {
                lists[k]->cheats[j].on = false;
            }
        }
        for (int j = 0; lists[0] && j < lists[0]->count; j++) {
            const cheat_t *cheat = &lists[0]->cheats[j];
            printf("%s\t%s\t", argv[i], cheat->name);
            for (int k = 0; k < cheat->code_count; k++) {
                const cheat_code_t *code = &lists[0]->codes[cheat->first_code + k];
                printf("%s%08X %04X", k ? "," : "", code->address, code->value);
            }
            for (size_t k = 0; k < GAMES; k++) {
                lists[k]->cheats[j].on = true;
                uint32_t *codes = cheat_list_build(lists[k]);
                lists[k]->cheats[j].on = false;
                print_program(games[k], codes);
                free(codes);
            }
            printf("\n");
        }
        for (size_t k = 0; k < GAMES; k++) {
            cheat_list_free(lists[k]);
        }
    }
    return 0;
}
