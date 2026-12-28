/**
 * @file file_seek.h
 * @brief Goes to a place in a large file without stopping the menu
 * @ingroup flashcart
 *
 * FatFs follows the chain of clusters from the start of the file. With small clusters that can be hundreds of sectors of the FAT,
 * for each jump back. This goes in steps, and remembers places in the last few large files.
 */

#ifndef FILE_SEEK_H__
#define FILE_SEEK_H__

#include <stdbool.h>
#include <stddef.h>

#include <fatfs/ff.h>

typedef enum {
    FILE_SEEK_DONE,
    FILE_SEEK_GOES_ON,  /**< Call it again in the next frame */
    FILE_SEEK_FAILED,
} file_seek_t;

/**
 * @brief Go near this place. From there, f_lseek() to the place itself reads nothing of the FAT.
 *
 * @param fil Open for reading only.
 * @param offset Before the end of the file.
 */
file_seek_t file_seek (FIL *fil, FSIZE_t offset);

/** @brief Read at once from any place. Only the first jumps in a large file take long. */
bool file_read_at (FIL *fil, FSIZE_t offset, void *out, UINT size);

/** @brief A place depends on the sectors of the FAT that were read on the way to it. */
void file_seek_card_read (LBA_t sector);

/** @brief A change in one of those sectors can mean other clusters. */
void file_seek_card_written (LBA_t sector, UINT count);

/** @brief It may be another card. */
void file_seek_forget_all (void);

/** @brief How often places were forgotten. After that, pack_ahead.c has to go through the files again. */
uint32_t file_seek_get_losses (void);

#endif /* FILE_SEEK_H__ */
