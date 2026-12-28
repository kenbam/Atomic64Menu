/**
 * @file flashcart.c
 * @brief Flashcart functions implementation
 * @ingroup flashcart
 */

#include <stddef.h>
#include <string.h>
#include <fatfs/ff.h>
#include <libcart/cart.h>
#include <libdragon.h>
#include <usb.h>

#include "utils/fs.h"
#include "utils/safe_file.h"
#include "utils/utils.h"
#include "flashcart.h"
#include "background_load.h"
#include "background_read.h"
#include "cart_memory.h"
#include "flashcart_utils.h"
#include "rom_preload.h"
#include "sector_cache.h"
#include "ed64/ed64_vseries.h"
#include "ed64/ed64_xseries.h"
#include "64drive/64drive.h"
#include "sc64/sc64.h"
#include "suspend/resident/layout.h"

/** Below the last 8 MB that the USB debug code uses. */
#define SC64_SECTOR_CACHE_ADDRESS   (0x13400000)
#define SC64_READ_BUFFER_ADDRESS    (SC64_SECTOR_CACHE_ADDRESS + SECTOR_CACHE_CART_MEMORY_SIZE)

_Static_assert(SC64_SECTOR_CACHE_ADDRESS >= STATE_CART_END, "A suspended game waits in this memory when the menu starts");

/** @brief Save sizes for different flashcart save types. */
static const size_t SAVE_SIZE[__FLASHCART_SAVE_TYPE_END] = {
    0,
    512,
    KiB(2),
    KiB(32),
    KiB(96),
    KiB(128),
    KiB(128),
    KiB(128),
};

char __real_usb_initialize (void);
char __real_usb_write (int type, const void *data, int size);
unsigned long __real_usb_poll (void);

static bool cart_memory_reserved = false;

/** Debug output to USB goes through the last 8 MB of cartridge memory, where a large game has its data. */
char __wrap_usb_write (int type, const void *data, int size) {
    // libdragon prints this from an interrupt, possibly while the card is being read with the same registers.
    static const char interrupt_text[] = "VI WARNING";
    if (size > (int)sizeof(interrupt_text) && memcmp(data, interrupt_text, sizeof(interrupt_text) - 1) == 0) {
        return 0;
    }
    if (cart_memory_reserved) {
        return 0;
    }
    background_read_make_way();
    return __real_usb_write(type, data, size);
}

char __wrap_usb_initialize (void) {
    background_read_make_way();
    return __real_usb_initialize();
}

/** Nothing arrived, as long as asking would mean to wait. */
unsigned long __wrap_usb_poll (void) {
    return background_read_is_busy() ? 0 : __real_usb_poll();
}

bool flashcart_is_memory_reserved (void) {
    return cart_memory_reserved;
}

static void use_cart_memory (void) {
    cart_memory_reserved = false;
    if (cart_type == CART_SC) {
        sector_cache_use_cart_memory((void *)SC64_SECTOR_CACHE_ADDRESS);
        background_read_use_cart_memory((void *)SC64_READ_BUFFER_ADDRESS);
    }
}

/** From now on the cartridge memory belongs to the game. What rom_preload loaded stays until something else is written there. */
static bool reserve_cart_memory (void) {
    if (cart_memory_is_kept()) {
        return false;
    }
    cart_memory_reserved = true;
    background_read_use_cart_memory(NULL);
    sector_cache_use_cart_memory(NULL);
    return true;
}

void flashcart_launch_failed (void) {
    if (cart_memory_reserved) {
        background_load_restart_all();
        use_cart_memory();
    }
}

/**
 * @brief Dummy initialization function for flashcart.
 * 
 * @return flashcart_err_t Error code.
 */
static flashcart_err_t dummy_init (void) {
    return FLASHCART_OK;
}

/**
 * @brief Dummy function to check if a feature is supported by the flashcart.
 * 
 * @param feature The feature to check.
 * @return true if the feature is supported, false otherwise.
 */
static bool dummy_has_feature (flashcart_features_t feature) {
    switch (feature) {
        default:
            return false;
    }
}

/**
 * @brief Dummy function to get the flashcart firmware version.
 *
 * @return flashcart_firmware_version_t A zeroed firmware version.
 */
static flashcart_firmware_version_t dummy_get_firmware_version (void) {
    return (flashcart_firmware_version_t) { 0 };
}

/**
 * @brief Dummy function to load a ROM into the flashcart.
 * 
 * @param rom_path Path to the ROM file.
 * @param progress Progress callback function.
 * @return flashcart_err_t Error code.
 */
static flashcart_err_t dummy_load_rom (char *rom_path, flashcart_progress_callback_t *progress) {
    return FLASHCART_OK;
}

/**
 * @brief Dummy function to load a file into the flashcart.
 * 
 * @param file_path Path to the file.
 * @param rom_offset ROM offset.
 * @param file_offset File offset.
 * @return flashcart_err_t Error code.
 */
static flashcart_err_t dummy_load_file (char *file_path, uint32_t rom_offset, uint32_t file_offset) {
    return FLASHCART_OK;
}

/**
 * @brief Dummy function to load a save file into the flashcart.
 * 
 * @param save_path Path to the save file.
 * @return flashcart_err_t Error code.
 */
static flashcart_err_t dummy_load_save (char *save_path) {
    return FLASHCART_OK;
}

/**
 * @brief Dummy function to set the save type for the flashcart.
 * 
 * @param save_type The save type.
 * @return flashcart_err_t Error code.
 */
static flashcart_err_t dummy_set_save_type (flashcart_save_type_t save_type) {
    return FLASHCART_OK;
}

/** @brief Flashcart structure with dummy functions. */
static flashcart_t *flashcart = &((flashcart_t) {
    .init = dummy_init,
    .deinit = NULL,
    .has_feature = dummy_has_feature,
    .get_firmware_version = dummy_get_firmware_version,
    .load_rom = dummy_load_rom,
    .load_file = dummy_load_file,
    .load_save = dummy_load_save,
    .load_64dd_ipl = NULL,
    .load_64dd_disks = NULL,
    .set_save_type = dummy_set_save_type,
    .set_save_writeback = NULL,
    .set_next_boot_mode = NULL,
});

#ifdef NDEBUG
    // HACK: libdragon mocks every debug function if NDEBUG flag is enabled.
    //       Code below reverts that and point to real function instead.
    #undef debug_init_sdfs
    bool debug_init_sdfs (const char *prefix, int npart);
#endif

/**
 * @brief Convert a flashcart error code to a human-readable message.
 * 
 * @param err The flashcart error code.
 * @return char* The error message.
 */
char *flashcart_convert_error_message (flashcart_err_t err) {
    switch (err) {
        case FLASHCART_OK: return "No error";
        case FLASHCART_ERR_OUTDATED: return "The firmware of the flashcart is too old.";
        case FLASHCART_ERR_SD_CARD: return "The SD card can't be read.";
        case FLASHCART_ERR_ARGS: return "Invalid argument passed to flashcart function";
        case FLASHCART_ERR_LOAD: return "The flashcart can't load the menu data.";
        case FLASHCART_ERR_INT: return "The flashcart reported an error.";
        case FLASHCART_ERR_FUNCTION_NOT_SUPPORTED: return "Flashcart doesn't support this function";
        default: return "The flashcart doesn't answer.";
    }
}

/** FatFs only mounts the card on the first use, and every file would seem broken if that fails. */
static bool card_can_be_read (void) {
    for (int i = 0; i < 3; i++) {
        if (directory_exists("/")) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Initialize the flashcart.
 * 
 * @param storage_prefix Pointer to the storage prefix.
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_init (const char **storage_prefix) {
    flashcart_err_t err;

    *storage_prefix = "sd:/";
    bool sd_card_initialized = debug_init_sdfs(*storage_prefix, -1);

    switch (cart_type) {
        case CART_CI:   // 64drive
            flashcart = d64_get_flashcart();
            break;

        case CART_EDX:  // Official EverDrive 64 Series X 
            flashcart = ed64_xseries_get_flashcart();
            break;

        case CART_ED:   // Series V EverDrive-64 or clone
            flashcart = ed64_vseries_get_flashcart();
            break;

        case CART_SC:   // SummerCart64
            flashcart = sc64_get_flashcart();
            break;

        default:        // Probably emulator
            *storage_prefix = "rom:/";
            debug_init_isviewer();
            break;
    }

#ifndef NDEBUG
    // NOTE: Some flashcarts doesn't have USB port, can't throw error here
    debug_init_usblog();
#endif

    if ((err = flashcart->init()) != FLASHCART_OK) {
        return err;
    }

    if ((cart_type != CART_NULL) && (!sd_card_initialized || !card_can_be_read())) {
        return FLASHCART_ERR_SD_CARD;
    }

    use_cart_memory();

    return FLASHCART_OK;
}

/**
 * @brief Deinitialize the flashcart.
 * 
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_deinit (void) {
    if (flashcart->deinit) {
        return flashcart->deinit();
    }

    return FLASHCART_OK;
}

/**
 * @brief Check if the flashcart has a specific feature.
 * 
 * @param feature The feature to check.
 * @return true if the feature is supported, false otherwise.
 */
bool flashcart_has_feature (flashcart_features_t feature) {
    return flashcart->has_feature(feature);
}

/**
 * @brief Check whether the flashcart driver reports a firmware version.
 *
 * @return bool True if supported.
 */
bool flashcart_has_firmware_version (void) {
    return (flashcart->get_firmware_version != NULL);
}

/**
 * @brief Get the firmware version of the flashcart.
 * 
 * @return flashcart_firmware_version_t The firmware version.
 */
flashcart_firmware_version_t flashcart_get_firmware_version (void) {
    if (!flashcart->get_firmware_version) {
        return (flashcart_firmware_version_t) { 0 };
    }

    return flashcart->get_firmware_version();
}

/**
 * @brief Load a ROM into the flashcart.
 * 
 * @param rom_path Path to the ROM file.
 * @param byte_swap Flag indicating whether to byte swap the ROM.
 * @param progress Progress callback function.
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_load_rom (char *rom_path, bool byte_swap, flashcart_progress_callback_t *progress) {
    flashcart_err_t err;

    if (rom_path == NULL) {
        return FLASHCART_ERR_ARGS;
    }

    if (!reserve_cart_memory()) {
        return FLASHCART_ERR_INT;
    }

    cart_card_byteswap = byte_swap;
    err = flashcart->load_rom(rom_path, progress);
    cart_card_byteswap = false;
    rom_preload_cancel();

    return err;
}

/**
 * @brief Load a file into the flashcart.
 * 
 * @param file_path Path to the file.
 * @param rom_offset ROM offset.
 * @param file_offset File offset.
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_load_file (char *file_path, uint32_t rom_offset, uint32_t file_offset) {
    if ((file_path == NULL) || ((file_offset % FS_SECTOR_SIZE) != 0)) {
        return FLASHCART_ERR_ARGS;
    }

    if (!reserve_cart_memory()) {
        return FLASHCART_ERR_INT;
    }
    rom_preload_cancel();

    return flashcart->load_file(file_path, rom_offset, file_offset);
}

static bool save_is_open = false;

static bool create_blank_save (const char *path, size_t size) {
    FILE *f = safe_file_open(path);
    if (!f) {
        return false;
    }
    uint8_t blank[1024];
    memset(blank, 0xFF, sizeof(blank));
    for (size_t written = 0; written < size; written += sizeof(blank)) {
        fwrite(blank, 1, MIN(size - written, sizeof(blank)), f);
    }
    return safe_file_commit(f, path);
}

size_t flashcart_get_save_size (flashcart_save_type_t save_type) {
    return (save_type < __FLASHCART_SAVE_TYPE_END) ? SAVE_SIZE[save_type] : 0;
}

static flashcart_err_t load_save_file (char *path, size_t size) {
    int64_t actual;
    file_state_t state = safe_file_check_in_place(path, &actual, size);
    // A save that can't be read now must not be replaced by a blank one.
    if (state == FILE_ERROR) {
        return FLASHCART_ERR_LOAD;
    }
    if (state == FILE_MISSING || actual == 0) {
        if (!create_blank_save(path, size)) {
            return FLASHCART_ERR_LOAD;
        }
        actual = file_get_size(path);
    }
    if (actual != (int64_t)size) {
        return FLASHCART_ERR_LOAD;
    }

    flashcart_err_t err = flashcart->load_save(path);
    if (err != FLASHCART_OK || !flashcart->set_save_writeback) {
        return err;
    }
    return flashcart->set_save_writeback(path);
}

/**
 * @brief Load a save file into the flashcart.
 * 
 * @param save_path Path to the save file.
 * @param save_type The save type.
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_load_save (char *save_path, flashcart_save_type_t save_type) {
    flashcart_err_t err;

    if (save_type >= __FLASHCART_SAVE_TYPE_END) {
        return FLASHCART_ERR_ARGS;
    }

    if ((err = flashcart->set_save_type(save_type)) != FLASHCART_OK) {
        return err;
    }

    if ((save_path == NULL) || (save_type == FLASHCART_SAVE_TYPE_NONE)) {
        save_is_open = false;
        return FLASHCART_OK;
    }

    save_is_open = true;
    if ((err = load_save_file(save_path, SAVE_SIZE[save_type])) != FLASHCART_OK) {
        save_is_open = flashcart->set_save_type(FLASHCART_SAVE_TYPE_NONE) != FLASHCART_OK;
    }
    return err;
}

bool flashcart_save_is_open (void) {
    return save_is_open;
}

/**
 * @brief Load the 64DD IPL into the flashcart.
 * 
 * @param ipl_path Path to the IPL file.
 * @param progress Progress callback function.
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_load_64dd_ipl (char *ipl_path, flashcart_progress_callback_t *progress) {
    if (!flashcart->load_64dd_ipl) {
        return FLASHCART_ERR_FUNCTION_NOT_SUPPORTED;
    }

    if (ipl_path == NULL) {
        return FLASHCART_ERR_ARGS;
    }

    if (!reserve_cart_memory()) {
        return FLASHCART_ERR_INT;
    }
    rom_preload_cancel();

    return flashcart->load_64dd_ipl(ipl_path, progress);
}

/**
 * @brief Insert the first 64DD disk. The button of the flashcart switches to the others.
 * 
 * @param disks The disks, all for the same type of drive.
 * @param count The number of disks, up to FLASHCART_DISKS_MAX.
 * @param progress Progress callback function.
 * @return flashcart_err_t Error code.
 */
flashcart_err_t flashcart_load_64dd_disks (flashcart_disk_t *disks, int count, flashcart_progress_callback_t *progress) {
    if (!flashcart->load_64dd_disks) {
        return FLASHCART_ERR_FUNCTION_NOT_SUPPORTED;
    }

    if ((disks == NULL) || (count < 1) || (count > FLASHCART_DISKS_MAX)) {
        return FLASHCART_ERR_ARGS;
    }

    if (!reserve_cart_memory()) {
        return FLASHCART_ERR_INT;
    }
    rom_preload_cancel();

    return flashcart->load_64dd_disks(disks, count, progress);
}

flashcart_err_t flashcart_set_next_boot_mode (flashcart_reboot_mode_t boot_mode) {
    if (!flashcart->set_next_boot_mode) {
        return FLASHCART_ERR_FUNCTION_NOT_SUPPORTED;
    }

    return flashcart->set_next_boot_mode(boot_mode);
}

flashcart_err_t flashcart_get_setting_u32 (uint32_t id, uint32_t *value) {
    if (!flashcart->get_setting_u32) {
        return FLASHCART_ERR_FUNCTION_NOT_SUPPORTED;
    }
    if (!value) {
        return FLASHCART_ERR_ARGS;
    }
    return flashcart->get_setting_u32(id, value);
}

flashcart_err_t flashcart_set_setting_u32 (uint32_t id, uint32_t value) {
    if (!flashcart->set_setting_u32) {
        return FLASHCART_ERR_FUNCTION_NOT_SUPPORTED;
    }
#ifdef FEATURE_PERF_TRACE
    // The next menu would count the time after a stopped test as playtime.
    if (sector_cache_is_read_only()) {
        return FLASHCART_OK;
    }
#endif
    return flashcart->set_setting_u32(id, value);
}
