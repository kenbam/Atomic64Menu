/**
 * @file snes_header.c
 * @brief What an SNES game says about its cartridge
 * @ingroup menu
 */

#include <stddef.h>
#include <stdint.h>

#include "snes_header.h"

const char *snes_header_get_missing_chip (FILE *f, long long size, bool has_expansion_pak) {
    uint8_t bytes[33];
    const uint8_t *header = &bytes[1];
    long start = (size & 0x3FF) == 0x200 ? 0x200 : 0;   // Some copiers put 512 bytes in front
    if (fseek(f, start + 0x7FBF, SEEK_SET) != 0 || fread(bytes, 1, sizeof(bytes), f) != sizeof(bytes)) {
        return NULL;
    }
    int complement = header[0x1C] | (header[0x1D] << 8), checksum = header[0x1E] | (header[0x1F] << 8);
    int map = header[0x15] & 0x2F, chips = header[0x16];
    if ((complement ^ checksum) != 0xFFFF) {
        return NULL;
    }
    return map == 0x20 && ((chips >= 0x13 && chips <= 0x15) || chips == 0x1A) ? "Super FX"
        : map == 0x23 && chips >= 0x32 && chips <= 0x36 ? "SA-1"
        : map == 0x22 && (chips == 0x43 || chips == 0x45) ? "S-DD1"
        : !has_expansion_pak && map == 0x20 && chips == 0xF3 && bytes[0] == 0x10 && header[0x1A] == 0x33 ? "Cx4" : NULL;
}
