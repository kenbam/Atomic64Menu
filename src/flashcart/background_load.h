/**
 * @file background_load.h
 * @brief Loads a part of a file into cartridge memory while the menu goes on
 * @ingroup flashcart
 */

#ifndef BACKGROUND_LOAD_H__
#define BACKGROUND_LOAD_H__

#include <stdbool.h>
#include <stdint.h>

#include <fatfs/ff.h>

#include "background_read.h"

/** A file in more pieces than this is only loaded up to there. */
#define BACKGROUND_LOAD_RUNS    (48)

/** Memory of the SC64 for this. Below it is the menu, which the Makefile keeps smaller than that. Above it are heartbeat.c and the sector cache. */
#define BACKGROUND_LOAD_MEMORY_START    (0x10400000)
#define BACKGROUND_LOAD_MEMORY_END      (0x133F0000)

/** Sectors that follow each other on the card. */
typedef struct {
    LBA_t sector;
    uint32_t count;
} sector_run_t;

typedef struct background_load {
    FIL fil;
    bool active;            /**< There is more to load */
    bool byte_swap;
    uint32_t address;       /**< PI address of the start of the file, even if that part isn't loaded */
    uint32_t start;         /**< Offsets in the file. What is between start and done is in memory. */
    uint32_t done;
    uint32_t end;
    background_read_t read;
    uint32_t sector;        /**< The next read, or the one that is running */
    uint32_t read_size;     /**< 0 if that isn't known yet */
    sector_run_t runs[BACKGROUND_LOAD_RUNS];    /**< Where all of this came from, also the part that is still being read */
    int run_count;
    struct background_load *next;
} background_load_t;

/**
 * @brief Prepare to load a file from `start` to `end`, or to the end of the file. Both are multiples of 512.
 *
 * @param load Static memory, set to 0 before the first use.
 * @return false if the flashcart can't do it, or there is nothing to load.
 */
bool background_load_open (background_load_t *load, const char *path, uint32_t address, uint32_t start, uint32_t end, bool byte_swap);

/** @brief Load a bit more. Call it once per frame, after everything else. */
void background_load_poll (background_load_t *load);

/** @brief Whether this part of the file is in cartridge memory. */
bool background_load_has (const background_load_t *load, uint32_t offset, uint32_t size);

/** @brief Whether what was loaded is still the content of this open file. */
bool background_load_is_from (const background_load_t *load, FIL *fil);

/** @brief Stop, and treat nothing as loaded. Never waits. */
void background_load_forget (background_load_t *load);

/** @brief Something else was written to the cartridge memory, so load all of it again. */
void background_load_restart_all (void);

/** @brief For another card. */
void background_load_forget_all (void);

/** @brief These sectors change, so forget the files they belong to. */
void background_load_card_written (LBA_t sector, UINT count);

#endif /* BACKGROUND_LOAD_H__ */
