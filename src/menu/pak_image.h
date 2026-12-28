/**
 * @file pak_image.h
 * @brief The contents of a Controller Pak in memory: list, add, and delete saves
 * @ingroup menu
 *
 * Nothing in here touches a real pak or the SD card.
 */

#ifndef PAK_IMAGE_H__
#define PAK_IMAGE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PAK_BLOCK_SIZE          (32)        /**< What the controller transfers at once */
#define PAK_PAGE_SIZE           (256)       /**< What a save is made of */
#define PAK_BANK_SIZE           (32768)
#define PAK_BANK_PAGES          (PAK_BANK_SIZE / PAK_PAGE_SIZE)
#define PAK_MAX_BANKS           (62)
#define PAK_MAX_NOTES           (16)
#define PAK_LABEL_SIZE          (32)        /**< First block of a pak. Games don't use it. */
#define PAK_NOTE_HEADER_SIZE    (32)        /**< Entry of a save in the table on the pak */

/** @brief Pages at the start of a pak with the ID, the page tables and the list of saves. */
#define PAK_HEADER_PAGES(banks) (3 + ((banks) * 2))

/** @brief A save on a pak ("note" in Nintendo's words). */
typedef struct {
    int index;          /**< Position in the table on the pak */
    char game_code[5];
    char name[64];      /**< Name and extension in UTF-8 */
    int pages;          /**< Size, or -1 if the save is damaged */
} pak_note_t;

/** @brief What is on a pak. */
typedef struct {
    int banks;
    int free_pages;
    int total_pages;
    int count;
    pak_note_t notes[PAK_MAX_NOTES];
} pak_contents_t;

/**
 * @brief Read the size of a pak from its first page.
 *
 * @param data First page of the pak.
 * @return int Number of banks, or 0 if a game would call this pak broken.
 */
int pak_image_banks (const uint8_t *data);

/**
 * @brief List the saves.
 *
 * @param data At least PAK_HEADER_PAGES(pak_image_banks(data)) pages.
 * @param contents Filled in, all zero if the pak is broken.
 * @return bool false if the pak is broken.
 */
bool pak_image_list (const uint8_t *data, pak_contents_t *contents);

/** @brief Make the header of an empty pak, PAK_HEADER_PAGES(banks) pages. The serial number tells paks apart. */
void pak_image_format (uint8_t *header, int banks, const uint8_t serial[24]);

/** @brief Get the serial number of a pak, or NULL if it is broken. */
const uint8_t *pak_image_serial (const uint8_t *data);

/** @brief Delete a save. Only the header changes. */
bool pak_image_delete_note (uint8_t *header, int index);

/**
 * @brief Start a copy of a save.
 *
 * @param header Header of the pak.
 * @param index Position of the save.
 * @param note Set to the header of the save and room for its pages, to free after use. NULL if there isn't enough memory.
 * @param size Set to the size of note.
 * @param pages Set to the pages of the pak that go after the header, PAK_BANK_PAGES for each bank is enough.
 * @return bool false if the save is damaged.
 */
bool pak_image_start_note (const uint8_t *header, int index, uint8_t **note, size_t *size, uint16_t *pages);

/**
 * @brief Make room for a save. It replaces the same save of the same game.
 *
 * @param header Header of the pak. Unchanged if this fails.
 * @param note Header and pages, as in the file of a save.
 * @param size Size of note.
 * @param pages Set to the pages of the pak where the save goes, PAK_BANK_PAGES for each bank is enough.
 * @return int Number of pages, 0 if there is no room, or -1 if there isn't enough memory.
 */
int pak_image_add_note (uint8_t *header, const uint8_t *note, size_t size, uint16_t *pages);

/** @brief Check the header of a save that was read from a file. */
bool pak_note_header_is_valid (const uint8_t *header);

/** @brief Read the game code and name in a header. */
void pak_note_header_describe (const uint8_t *header, pak_note_t *note);

/** @brief Make a header from "GAME.01-NAME.EXT", the way older versions named the files. */
bool pak_note_header_parse (const char *text, uint8_t *header);

#endif
