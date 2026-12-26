/**
 * @file rom_preload.h
 * @brief Loads a game into cartridge memory while its page is open, so that it starts sooner
 * @ingroup flashcart
 *
 * The start of the game can't be loaded before the launch, the menu itself is in that memory.
 */

#ifndef ROM_PRELOAD_H__
#define ROM_PRELOAD_H__

#include <stdbool.h>
#include <stdint.h>

#include <fatfs/ff.h>

/** @brief Start to load a ROM, and forget the one before. Takes the same as flashcart_load_rom(). */
void rom_preload_start (const char *path, bool byte_swap);

/** @brief Load a bit more. Call it once per frame, after everything else. Returns false if there is nothing to load. */
bool rom_preload_poll (void);

/** @brief Forget the ROM. Never waits. */
void rom_preload_cancel (void);

/** @brief Take cartridge memory from the end of what games can use. Returns its PI address, or 0. */
uint32_t rom_preload_reserve (uint32_t size);

/**
 * @brief Load the ROM that is about to start, except for what is already there.
 *
 * Call it before anything else is written into cartridge memory.
 *
 * @param fil The open ROM file, with its size rounded up to whole sectors. Its position is at `size` after this.
 * @param size How much of the file to load.
 * @param progress Gets a value from 0 to 1, or NULL.
 */
FRESULT rom_preload_finish (const char *path, bool byte_swap, FIL *fil, uint32_t size, void (*progress) (float progress));

#endif /* ROM_PRELOAD_H__ */
