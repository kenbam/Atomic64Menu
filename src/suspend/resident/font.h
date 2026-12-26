/**
 * @file font.h
 * @brief Letters for the panel
 * @ingroup suspend
 */

#ifndef SUSPEND_FONT_H__
#define SUSPEND_FONT_H__

#include <stdint.h>

#define FONT_WIDTH              (5)
#define FONT_HEIGHT             (7)

/** @brief Get the lines of a letter, with the left pixel in bit 4. Unknown letters are blank. */
const uint8_t *font_get_letter(char letter);

#endif // SUSPEND_FONT_H__
