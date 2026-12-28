/**
 * @file menu_paths.h
 * @brief Centralized SD card directory path constants for the menu system.
 *
 * All "menu/..." path literals should reference these constants so directory
 * structure changes are a single-point edit.
 */

#ifndef MENU_PATHS_H__
#define MENU_PATHS_H__

#ifdef PANEL_AUTO
/** A test must not change what the player has in there. As long as the other, a state keeps a path in it. */
#define MENU_DIR                "ptst"
#else
#define MENU_DIR                "menu"
#endif

#define MENU_DIR_METADATA       MENU_DIR "/metadata"
#define MENU_DIR_CACHE          MENU_DIR "/cache"
#define MENU_DIR_CACHE_THUMBS   MENU_DIR "/cache/thumbs"
#define MENU_DIR_MUSIC          MENU_DIR "/music"
#define MENU_DIR_BACKGROUND     MENU_DIR "/background"
#define MENU_DIR_BACKGROUNDS    MENU_DIR "/backgrounds"
#define MENU_DIR_VIRTUAL_PAKS   MENU_DIR "/virtual_paks"
#define MENU_DIR_PAK_BACKUPS    MENU_DIR "/pak_backups"
#define MENU_DIR_SAVE_HISTORY   MENU_DIR "/save_history"
#define MENU_DIR_PLAYERS        MENU_DIR "/players"

#endif
