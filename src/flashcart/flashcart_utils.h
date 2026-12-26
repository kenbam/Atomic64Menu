/**
 * @file flashcart_utils.h
 * @brief Flashcart utilities
 * @ingroup flashcart
 */

#ifndef FLASHCART_UTILS_H__
#define FLASHCART_UTILS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fatfs/ff.h>

#define SAVE_WRITEBACK_MAX_SECTORS  (256)

/**
 * @brief Address types for DMA operations.
 */
typedef enum {
    ADDRESS_TYPE_MEM, /**< Memory address type. */
    ADDRESS_TYPE_PI,  /**< Peripheral Interface address type. */
} address_type_t;

/**
 * @brief Perform a DMA read operation from the PI (Peripheral Interface).
 * 
 * @param src Source address.
 * @param dst Destination address.
 * @param length Length of data to read.
 */
void pi_dma_read_data (void *src, void *dst, size_t length);

/** @brief The same without waiting. Nothing may touch `dst` before dma_wait(). */
void pi_dma_read_data_start (void *src, void *dst, size_t length);

/**
 * @brief Perform a DMA write operation to the PI (Peripheral Interface).
 * 
 * @param src Source address.
 * @param dst Destination address.
 * @param length Length of data to write.
 */
void pi_dma_write_data (void *src, void *dst, size_t length);

/**
 * @brief Fix the file size in the FAT filesystem.
 * 
 * @param fil Pointer to the file object.
 */
void fatfs_fix_file_size (FIL *fil);

/**
 * @brief Read from a file into cartridge memory with as few SD commands as possible.
 *
 * f_read sends a command per cluster, this one joins clusters that follow each other on the card.
 *
 * @param fil Open file.
 * @param address Destination, a PI address.
 * @param size Bytes to read.
 * @param br Bytes that were read, fewer than `size` at the end of the file.
 */
FRESULT fatfs_read_to_cart (FIL *fil, void *address, UINT size, UINT *br);

/**
 * @brief Find a part of a file on the card. Moves the file position.
 *
 * @param fil Open file.
 * @param offset Start of a sector inside the file.
 * @param size How many bytes to look for.
 * @param sector First sector on the card.
 * @param length Bytes that follow each other on the card from there, `size` at most.
 */
FRESULT fatfs_find_sectors (FIL *fil, FSIZE_t offset, UINT size, LBA_t *sector, UINT *length);

/**
 * @brief Get the file sectors in the FAT filesystem.
 * 
 * @param path Path to the file.
 * @param address Pointer to store the address of the file sectors.
 * @param address_type The type of address (memory or PI).
 * @param max_sectors Maximum number of sectors.
 * @param progress Called while a long list is written, or NULL.
 * @return true if successful, false otherwise.
 */
bool fatfs_get_file_sectors (char *path, uint32_t *address, address_type_t address_type, uint32_t max_sectors, void (*progress) (float progress));

#endif /* FLASHCART_UTILS_H__ */
