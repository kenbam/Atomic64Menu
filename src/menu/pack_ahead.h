/**
 * @file pack_ahead.h
 * @brief Goes through the packs with boxes and labels while the menu is idle
 * @ingroup menu
 *
 * FatFs finds a place in a file by following all clusters before it. For a pack that is in many pieces on the card, that takes 170 ms.
 * file_seek.c remembers places on the way, so after this the first box appears as fast as the others.
 */

#ifndef PACK_AHEAD_H__
#define PACK_AHEAD_H__

/** @brief Up to 3 ms of work, and nothing once all packs are done. Does the same again after file_seek.c had to forget its places. */
void pack_ahead_poll (const char *storage_prefix);

#endif /* PACK_AHEAD_H__ */
