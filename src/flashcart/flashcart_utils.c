/**
 * @file flashcart_utils.c
 * @brief Flashcart utility functions implementation
 * @ingroup flashcart
 */

#include <string.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "cart_memory.h"
#include "flashcart_utils.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define READ_MAX_SIZE   (128 * 1024)    // 256 sectors, a safe size for one SD command

/**
 * @brief Perform a DMA read operation from the PI (Peripheral Interface).
 * 
 * @param src Source address.
 * @param dst Destination address.
 * @param length Length of data to read.
 */
void pi_dma_read_data (void *src, void *dst, size_t length) {
    data_cache_hit_writeback_invalidate(dst, length);
    dma_read_async(dst, (uint32_t) (src), length);
    dma_wait();
}

void pi_dma_read_data_start (void *src, void *dst, size_t length) {
    data_cache_hit_writeback_invalidate(dst, length);
    dma_read_async(dst, (uint32_t) (src), length);
}

/**
 * @brief Perform a DMA write operation to the PI (Peripheral Interface).
 * 
 * @param src Source address.
 * @param dst Destination address.
 * @param length Length of data to write.
 */
void pi_dma_write_data (void *src, void *dst, size_t length) {
    assert((((uint32_t) (src)) & 0x07) == 0);
    assert((((uint32_t) (dst)) & 0x01) == 0);
    assert((length & 1) == 0);

    if (!cart_memory_may_write((uint32_t) (dst), length)) {
        debugf("A suspended game is at %p\n", dst);
        return;
    }
    data_cache_hit_writeback(src, length);
    dma_write_raw_async(src, (uint32_t) (dst), length);
    dma_wait();
}

/**
 * @brief Align the file size to the SD sector size to prevent partial sector load.
 * 
 * @param fil Pointer to the file object.
 */
void fatfs_fix_file_size (FIL *fil) {
    // HACK: Align file size to the SD sector size to prevent FatFs from doing partial sector load.
    //       We are relying on direct transfer from SD to SDRAM without CPU intervention.
    //       Sending some extra bytes isn't an issue here.
    fil->obj.objsize = ALIGN(f_size(fil), FS_SECTOR_SIZE);
}

/** First sector of the cluster at `offset`, a cluster boundary inside the file. Moves the file position. */
static FRESULT cluster_sector (FIL *fil, FSIZE_t offset, LBA_t *sector) {
    FATFS *fs = fil->obj.fs;
    // On the boundary itself FatFs still points to the previous cluster, and inside a sector it reads that sector.
    FRESULT result = f_lseek(fil, offset + FS_SECTOR_SIZE);
    if (result != FR_OK) {
        return result;
    }
    if (fil->clust < 2 || fil->clust >= fs->n_fatent) {
        return FR_INT_ERR;
    }
    *sector = fs->database + ((LBA_t)fs->csize * (fil->clust - 2));
    return FR_OK;
}

FRESULT fatfs_find_sectors (FIL *fil, FSIZE_t offset, UINT size, LBA_t *sector, UINT *length) {
    uint32_t cluster_size = fil->obj.fs->csize * FS_SECTOR_SIZE;
    uint32_t skip = offset % cluster_size;
    LBA_t first = 0, next = 0;

    FRESULT result = cluster_sector(fil, offset - skip, &first);
    UINT found = cluster_size - skip;
    while (result == FR_OK && found < size) {
        result = cluster_sector(fil, offset + found, &next);
        if (result != FR_OK || next != first + ((skip + found) / FS_SECTOR_SIZE)) {
            break;
        }
        found += cluster_size;
    }
    *sector = first + (skip / FS_SECTOR_SIZE);
    *length = MIN(found, size);
    return result;
}

FRESULT fatfs_read_to_cart (FIL *fil, void *address, UINT size, UINT *br) {
    FATFS *fs = fil->obj.fs;
    uint32_t cluster_size = fs->csize * FS_SECTOR_SIZE;
    uint8_t *out = address;
    FSIZE_t offset = f_tell(fil);
    FRESULT result = FR_OK;

    if (size > f_size(fil) - offset) {
        size = f_size(fil) - offset;
    }
    *br = 0;
    if (!cart_memory_may_write((uint32_t) (address), size)) {
        return FR_DENIED;
    }

    while (result == FR_OK && *br < size) {
        UINT left = size - *br;
        UINT length = cluster_size - (offset % cluster_size);

        if (length < cluster_size || left < cluster_size) {
            UINT read;
            length = MIN(length, left);
            result = f_read(fil, out, length, &read);
            if (result == FR_OK && read != length) {
                result = FR_INT_ERR;
            }
        } else {
            LBA_t first;
            UINT whole_clusters = MIN(left, MAX(READ_MAX_SIZE, cluster_size));
            result = fatfs_find_sectors(fil, offset, whole_clusters - (whole_clusters % cluster_size), &first, &length);
            if (result == FR_OK && disk_read(fs->pdrv, out, first, length / FS_SECTOR_SIZE) != RES_OK) {
                result = FR_DISK_ERR;
            }
            if (result == FR_OK) {
                result = f_lseek(fil, offset + length);
            }
        }

        if (result == FR_OK) {
            offset += length;
            out += length;
            *br += length;
        }
    }
    return result;
}

/**
 * @brief Get the file sectors in the FAT filesystem.
 * 
 * @param path Path to the file.
 * @param address Pointer to store the address of the file sectors.
 * @param type The type of address (memory or PI).
 * @param max_sectors Maximum number of sectors.
 * @param progress Called while a long list is written, or NULL.
 * @return true if an error occurred, false otherwise.
 */
bool fatfs_get_file_sectors (char *path, uint32_t *address, address_type_t type, uint32_t max_sectors, void (*progress) (float progress)) {
    FATFS *fs;
    FIL fil;
    bool error = false;

    if (f_open(&fil, strip_fs_prefix(path), FA_READ) != FR_OK) {
        return true;
    }

    fatfs_fix_file_size(&fil);

    fs = fil.obj.fs;

    uint32_t sector_count = MIN(f_size(&fil) / FS_SECTOR_SIZE, max_sectors);
    // Writing them to the cartridge one by one takes 0.4 seconds for a disk.
    uint32_t list[512] __attribute__((aligned(16)));
    uint32_t listed = 0;

    for (uint32_t file_sector = 0; file_sector < sector_count; file_sector += fs->csize) {
        // The end of the first sector: FatFs is in the right cluster and doesn't read the sector.
        if ((f_lseek(&fil, (file_sector + 1) * FS_SECTOR_SIZE)) != FR_OK) {
            error = true;
            break;
        }

        uint32_t cluster = fil.clust;

        if ((cluster < 2) || (cluster >= fs->n_fatent)) {
            error = true;
            break;
        }

        uint32_t cluster_sector = (fs->database + ((LBA_t) (fs->csize) * (cluster - 2)));

        for (uint32_t i = 0; i < fs->csize; i++) {
            if ((file_sector + i) >= sector_count) {
                break;
            }

            list[listed++] = cluster_sector + i;

            if (listed == sizeof(list) / sizeof(list[0]) || (file_sector + i + 1) == sector_count) {
                switch (type) {
                    case ADDRESS_TYPE_MEM:
                        memcpy(address, list, listed * sizeof(uint32_t));
                        break;

                    case ADDRESS_TYPE_PI:
                        pi_dma_write_data(list, address, listed * sizeof(uint32_t));
                        break;
                }

                address += listed;
                listed = 0;
                if (progress) {
                    progress((float) (file_sector + i + 1) / sector_count);
                }
            }
        }
    }

    if (f_close(&fil) != FR_OK) {
        error = true;
    }

    return error;
}
