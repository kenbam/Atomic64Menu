/**
 * @file manual_pages.h
 * @brief Remembers the page on which a manual was closed
 * @ingroup menu
 */

#ifndef MANUAL_PAGES_H__
#define MANUAL_PAGES_H__

/** @brief Set the file. It is read when it is needed first. */
void manual_pages_init (const char *path);

/** @brief Get the page of the manual in this folder, or `fallback` if it was not opened before. */
int manual_pages_get (const char *manual, int fallback);

/** @brief Remember a page. Only writes to the card if it is another one. */
void manual_pages_set (const char *manual, int page);

#endif /* MANUAL_PAGES_H__ */
