/**
 * @file pak_io.h
 * @brief Read and write a real Controller Pak
 * @ingroup menu
 *
 * A bank takes about two seconds. Music keeps playing meanwhile, and the progress callback draws.
 */

#ifndef PAK_IO_H__
#define PAK_IO_H__

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PAK_OK,
    PAK_ERR_MISSING,            /**< No Controller Pak, or it was pulled out */
    PAK_ERR_READ,
    PAK_ERR_WRITE,
    PAK_ERR_CHANGED,            /**< Another pak was put in */
    PAK_ERR_TOO_SMALL,          /**< The data needs a pak with more banks */
    PAK_ERR_WRONG_SIZE,         /**< The ID of the pak names more banks than it has */
    PAK_ERR_NO_ROOM,            /**< Not enough free pages for a save */
    PAK_ERR_MEMORY,
    PAK_ERR_FILE_READ,
    PAK_ERR_FILE_LOST,          /**< It failed while it was written to the pak */
    PAK_ERR_FILE_WRITE,
    PAK_ERR_FILE_DAMAGED,
    PAK_ERR_NOTE_DAMAGED,
    PAK_ERR_IN_USE,             /**< It holds a virtual pak */
    PAK_ERR_OTHER_PAK,          /**< The pak with the virtual pak isn't here, but another one is */
    PAK_ERR_WAITING,            /**< A virtual pak can't start while another is on a pak */
    PAK_ERR_NEEDS_PAK,          /**< A virtual pak needs a real one in controller 1 */
} pak_err_t;

/** @brief Called often while working. The message fits in the loader component. */
typedef void (*pak_progress_t) (float progress, const char *message);

/** @brief Get a sentence for the user. */
const char *pak_error_text (pak_err_t err);

/** @brief Check for a Controller Pak. A Rumble Pak or an empty slot is false. */
bool pak_io_is_present (int port);

/** @brief Right after power on it takes a moment until paks are found. Wait up to half a second for one. */
void pak_io_wait_for_pak (void);

/**
 * @brief Read pages. Those of the first bank are read from the selected one, and nothing is written.
 *
 * @param port Controller, from 0.
 * @param first First page, counted over all banks.
 * @param count Number of pages.
 * @param data Filled in.
 * @param progress Optional.
 * @param message Shown with the progress.
 */
pak_err_t pak_io_read (int port, int first, int count, uint8_t *data, pak_progress_t progress, const char *message);

/** @brief Gets each bank that was read. Reading stops if this fails. */
typedef pak_err_t (*pak_use_bank_t) (void *context, int bank, const uint8_t *data);

/**
 * @brief Read a pak with memory for only one bank.
 *
 * @param port Controller, from 0.
 * @param banks Number of banks.
 * @param bank_data Memory for one bank.
 * @param use Called after each bank.
 * @param context Passed to use.
 * @param progress Optional.
 * @param message Shown with the progress.
 * @return pak_err_t What use got can only be trusted if this is PAK_OK. Another pak may have been put in.
 */
pak_err_t pak_io_read_banks (int port, int banks, uint8_t *bank_data, pak_use_bank_t use, void *context, pak_progress_t progress, const char *message);

/** @brief When to write the first block of a pak. */
typedef enum {
    PAK_LABEL_FIRST,
    PAK_LABEL_LAST,
} pak_label_order_t;

/** @brief Where pak_io_write_banks() gets one bank at a time. What the functions return is used until the next bank. */
typedef struct {
    /** What the pak has now, or NULL to read it from the pak into bank_data. */
    const uint8_t *(*get_current) (void *context, int bank);
    /** Sets what each of the PAK_BANK_PAGES pages should have. They can point into current. */
    pak_err_t (*get_wanted) (void *context, int bank, const uint8_t *current, const uint8_t **pages);
    uint8_t *bank_data;
    void *context;
} pak_banks_t;

/**
 * @brief Write whole banks and read them back. Blocks that are already right are skipped.
 *
 * @param port Controller, from 0.
 * @param first_page What the first page of the pak has now. Nothing is written to a pak with another one.
 * @param banks Number of banks.
 * @param source Where the contents come from.
 * @param order If power is lost, this tells whether the first block still has the old contents.
 * @param progress Optional.
 * @param message Shown with the progress.
 */
pak_err_t pak_io_write_banks (int port, const uint8_t *first_page, int banks, const pak_banks_t *source, pak_label_order_t order, pak_progress_t progress, const char *message);

/** @brief Point count entries of the table of get_wanted() at pages that follow each other. */
void pak_io_set_pages (const uint8_t **pages, const uint8_t *data, int count);

/**
 * @brief Select the first bank, whatever the ID says and a game left behind. Finds out whether the pak has bank selection.
 *
 * Some paks without banks take a selection for a write to their first block. That block is put back then.
 */
pak_err_t pak_io_select_first_bank (int port);

/**
 * @brief Find out by reading whether a pak has as many banks as its ID names, after pak_io_select_first_bank().
 *
 * @param sure False if it may have fewer. Then only pak_io_count_banks() can tell.
 */
pak_err_t pak_io_banks_differ (int port, int banks, bool *sure);

/** @brief Write the first block and read it back. */
pak_err_t pak_io_write_label (int port, const uint8_t *label);

/** @brief Count the banks a pak really has, after pak_io_select_first_bank(). Changes the first block for a moment. */
pak_err_t pak_io_count_banks (int port, int *banks);

#endif
