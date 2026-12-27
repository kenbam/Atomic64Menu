/**
 * @file font_file.c
 * @brief Read a font that the player made
 * @ingroup menu
 *
 * As mkfont writes it, version 11, packed with level 1 (LZ4) or not at all. All numbers are big endian.
 */

#include <errno.h>
#include <malloc.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font_file.h"

#define MAX_SIZE            (4 * 1024 * 1024)
#define ALIGNMENT           (32)

#define PACKED_START        (17)        // Bytes that are read of the packed file, more than its header has
#define FONT_HEADER         (100)
#define RANGE_SIZE          (12)
#define SPARSE_SIZE         (20)
#define GLYPH_SIZE          (8)
#define GLYPH_KERNING_SIZE  (4)
#define ATLAS_SIZE          (12)
#define KERNING_SIZE        (3)
#define SPRITE_HEADER       (8)
#define SPRITE_EXTRA        (128)       // Follows the pixels
#define PALETTE_SIZE        (2 * 256)

#define MAX_LINE            (128)       // Pixels. The screen has 480.
#define MAX_ATLASES         (64)
#define TEXTURE_MEMORY      (4096)

typedef struct {
    const uint8_t *data;
    size_t size;
} bytes_t;

static uint32_t get16 (const uint8_t *data) {
    return (data[0] << 8) | data[1];
}

static uint32_t get32 (const uint8_t *data) {
    return ((uint32_t)data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
}

/** The address of `count` things in the file, or NULL if they aren't all in there. */
static const uint8_t *get_part (bytes_t font, uint32_t offset, uint32_t count, uint32_t size, uint32_t alignment) {
    if (offset < FONT_HEADER || offset > font.size || offset % alignment != 0 || count > (font.size - offset) / size) {
        return NULL;
    }
    return font.data + offset;
}

static bool ranges_are_valid (bytes_t font, int glyphs) {
    uint32_t count = get32(&font.data[36]);
    const uint8_t *range = get_part(font, get32(&font.data[72]), count, RANGE_SIZE, 4);
    uint32_t sparse_offset = get32(&font.data[76]);
    if (!range || count == 0) {
        return false;
    }
    for (; count > 0; count--, range += RANGE_SIZE) {
        int32_t first = get32(&range[8]);
        if (first < 0 ? sparse_offset == 0 : first > glyphs || get32(&range[4]) > (uint32_t)(glyphs - first)) {
            return false;
        }
    }
    if (sparse_offset == 0) {
        return true;
    }
    // A hash table: numbers that lead to other numbers, which lead to glyphs
    const uint8_t *sparse = get_part(font, sparse_offset, 1, SPARSE_SIZE, 4);
    if (!sparse) {
        return false;
    }
    uint32_t values = get32(&sparse[8]);
    const uint8_t *value = get_part(font, get32(&sparse[16]), values, 2, 2);
    if (!value || values == 0 || get32(&sparse[4]) == 0 || !get_part(font, get32(&sparse[12]), get32(&sparse[4]), 2, 2)) {
        return false;
    }
    for (; values > 0; values--, value += 2) {
        if ((int16_t)get16(value) >= glyphs) {
            return false;
        }
    }
    return true;
}

static bool kerning_is_valid (bytes_t font, int glyphs) {
    uint32_t count = get32(&font.data[48]);
    uint32_t offset = get32(&font.data[84]);
    if (!get_part(font, get32(&font.data[92]), count, KERNING_SIZE, 1)) {
        return false;
    }
    if (offset == 0) {
        return true;
    }
    const uint8_t *glyph = get_part(font, offset, glyphs, GLYPH_KERNING_SIZE, 2);
    for (int i = 0; glyph && i < glyphs; i++, glyph += GLYPH_KERNING_SIZE) {
        // Without a first one, the glyph has none.
        if (get16(&glyph[0]) != 0 && (get16(&glyph[0]) >= count || get16(&glyph[2]) >= count)) {
            return false;
        }
    }
    return glyph;
}

static bool atlas_is_valid (bytes_t font, const uint8_t *atlas, uint32_t type) {
    static const uint8_t has_palette[] = { false, true, true, false, false };
    uint32_t size = get32(&atlas[4]);
    const uint8_t *sprite = get_part(font, get32(&atlas[0]), size, 1, 8);
    if (!sprite || size < SPRITE_HEADER + SPRITE_EXTRA) {
        return false;
    }
    uint32_t width = get16(&sprite[0]), height = get16(&sprite[2]);
    uint32_t format = sprite[5] & 0x1F, bits = 4 << (format & 3);
    bool is_color_index = (format >> 2) == 2;
    // RGBA, color index, gray with alpha, gray
    bool is_known = type == 4 ? format == 2 || format == 3 || format == 8 || format == 9
        : type == 3 ? format == 13 : has_palette[type] ? format == 8 : format == 16;
    if ((sprite[5] & 0xE0) != 0x80 || !is_known || width == 0 || width > 256 || height == 0 || height > 256) {
        return false;
    }
    uint32_t row = ((width * bits) + 7) / 8;
    uint32_t pixels = ((row * height) + 7) & ~7;
    if (pixels > size - SPRITE_HEADER - SPRITE_EXTRA) {
        return false;
    }
    const uint8_t *extra = &sprite[SPRITE_HEADER + pixels];
    uint32_t palette = get32(&extra[4]);
    uint32_t colors = format == 9 ? 256 : type == 1 ? 64 : type == 2 ? 32 : 16;
    if (is_color_index && (palette < SPRITE_HEADER || palette % 8 != 0 || palette > size || (size - palette) / 2 < colors)) {
        return false;
    }
    // Other flags are for smaller copies of the picture and for patterns, which a font doesn't have.
    uint32_t flags = get16(&extra[64]);
    bool fits = flags == 0x20 && ((row + 7) & ~7) * height <= TEXTURE_MEMORY / (is_color_index ? 2 : 1);
    if (get16(&extra[2]) != 6 || (flags != 0 && !fits)) {
        return false;
    }
    for (int i = 0; i < 7; i++) {
        if (get32(&extra[8 + (i * 8)]) != 0) {
            return false;
        }
    }
    return true;
}

static bool glyphs_are_valid (bytes_t font, int glyphs, uint32_t type) {
    uint32_t atlases = get32(&font.data[44]);
    const uint8_t *atlas = get_part(font, get32(&font.data[88]), atlases, ATLAS_SIZE, 4);
    const uint8_t *glyph = get_part(font, get32(&font.data[80]), glyphs, GLYPH_SIZE, 1);
    if (!atlas || !glyph || atlases == 0 || atlases > MAX_ATLASES) {
        return false;
    }
    for (uint32_t i = 0; i < atlases; i++) {
        if (!atlas_is_valid(font, &atlas[i * ATLAS_SIZE], type)) {
            return false;
        }
    }
    for (int i = 0; i < glyphs; i++, glyph += GLYPH_SIZE) {
        int width = (int8_t)glyph[3] - (int8_t)glyph[1], height = (int8_t)glyph[4] - (int8_t)glyph[2];
        uint32_t number = glyph[7] >> 2;
        if (number >= atlases || width < 0 || height < 0) {
            return false;
        }
        const uint8_t *sprite = &font.data[get32(&atlas[number * ATLAS_SIZE])];
        if ((uint32_t)(glyph[5] + width) > get16(&sprite[0]) || (uint32_t)(glyph[6] + height) > get16(&sprite[2])) {
            return false;
        }
    }
    return true;
}

static bool font_is_valid (bytes_t font) {
    const uint8_t *data = font.data;
    if (font.size < FONT_HEADER || memcmp(data, "FNT\x0B", 4) != 0) {
        return false;
    }
    uint32_t type = get32(&data[4]), glyphs = get32(&data[40]);
    int32_t ascent = get32(&data[12]), descent = get32(&data[16]), gap = get32(&data[20]);
    bool lines_fit = ascent > 0 && ascent <= MAX_LINE && descent <= MAX_LINE && descent >= -MAX_LINE
        && gap >= -MAX_LINE && gap <= MAX_LINE && ascent - descent + gap > 0;
    // Only the kerning uses the size, which is negative in some BMFonts.
    bool has_size = get32(&data[84]) == 0 || get32(&data[8]) <= MAX_LINE;
    uint32_t ellipsis = get16(&data[30]), repetitions = get16(&data[32]);
    bool has_ellipsis = ellipsis > 0 && ellipsis < glyphs && repetitions > 0 && repetitions <= 8;
    return type <= 4 && lines_fit && glyphs > 0 && glyphs <= INT16_MAX && has_ellipsis && has_size
        && get32(&data[64]) == 0 && get32(&data[68]) == 0       // The address of a function
        && ranges_are_valid(font, glyphs) && kerning_is_valid(font, glyphs) && glyphs_are_valid(font, glyphs, type);
}

/** A length that doesn't fit into four bits goes on until a byte that is not 255. */
static bool read_length (bytes_t *in, size_t *length) {
    if (*length < 15) {
        return true;
    }
    uint8_t byte;
    do {
        if (in->size == 0) {
            return false;
        }
        byte = *in->data++;
        in->size--;
        *length += byte;
    } while (byte == 255);
    return true;
}

/** The unpackers of libdragon write past the end when the file is damaged. */
static bool unpack (bytes_t in, uint8_t *out, size_t size) {
    size_t done = 0;
    while (in.size > 0) {
        uint8_t token = *in.data++;
        in.size--;
        size_t length = token >> 4;
        if (!read_length(&in, &length) || length > in.size || length > size - done) {
            return false;
        }
        memcpy(&out[done], in.data, length);
        in.data += length;
        in.size -= length;
        done += length;
        if (in.size == 0) {
            break;      // The last part has no copy
        }
        if (in.size < 2) {
            return false;
        }
        size_t distance = in.data[0] | (in.data[1] << 8);
        in.data += 2;
        in.size -= 2;
        length = token & 15;
        if (!read_length(&in, &length)) {
            return false;
        }
        length += 4;
        if (distance == 0 || distance > done || length > size - done) {
            return false;
        }
        for (; length > 0; length--, done++) {
            out[done] = out[done - distance];
        }
    }
    return done == size;
}

static bool read_number (const uint8_t *data, size_t *position, uint32_t *number) {
    *number = 0;
    for (int shift = 0; shift < 28 && *position < PACKED_START; shift += 7) {
        uint8_t byte = data[(*position)++];
        *number |= (uint32_t)(byte & 0x7F) << shift;
        if (byte < 0x80) {
            return true;
        }
    }
    return false;
}

/** Replaces the file in memory with what is packed in it. */
static font_file_result_t unpack_file (uint8_t **data, size_t *size) {
    size_t start = 5;
    uint32_t packed_size, unpacked_size, margin;
    bool is_known = *size >= PACKED_START && (*data)[3] == '5' && ((*data)[4] >> 4 & 3) == 1
        && read_number(*data, &start, &packed_size) && read_number(*data, &start, &unpacked_size) && read_number(*data, &start, &margin);
    start += start & 1;
    if (!is_known || packed_size != *size - start || unpacked_size < FONT_HEADER || unpacked_size > MAX_SIZE) {
        return FONT_FILE_BAD;
    }
    uint8_t *unpacked = memalign(ALIGNMENT, unpacked_size);
    if (!unpacked) {
        return FONT_FILE_NO_MEMORY;
    }
    if (!unpack((bytes_t) { *data + start, packed_size }, unpacked, unpacked_size)) {
        free(unpacked);
        return FONT_FILE_BAD;
    }
    free(*data);
    *data = unpacked;
    *size = unpacked_size;
    return FONT_FILE_OK;
}

static font_file_result_t read_file (const char *path, uint8_t **data, size_t *size) {
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        return errno == ENOENT ? FONT_FILE_MISSING : FONT_FILE_UNREADABLE;
    }
    setbuf(file, NULL);
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    font_file_result_t result = length < 0 ? FONT_FILE_UNREADABLE : length < PACKED_START || length > MAX_SIZE ? FONT_FILE_BAD : FONT_FILE_OK;
    *data = result == FONT_FILE_OK ? memalign(ALIGNMENT, length) : NULL;
    if (result == FONT_FILE_OK && !*data) {
        result = FONT_FILE_NO_MEMORY;
    }
    if (*data && (fseek(file, 0, SEEK_SET) != 0 || fread(*data, 1, length, file) != (size_t)length)) {
        result = FONT_FILE_UNREADABLE;
    }
    fclose(file);
    *size = length;
    return result;
}

font_file_result_t font_file_load (const char *path, void **data, size_t *size) {
    uint8_t *font = NULL;
    size_t font_size;
    font_file_result_t result = read_file(path, &font, &font_size);
    if (result == FONT_FILE_OK && memcmp(font, "DCA", 3) == 0) {
        result = unpack_file(&font, &font_size);
    }
    if (result == FONT_FILE_OK && !font_is_valid((bytes_t) { font, font_size })) {
        result = FONT_FILE_BAD;
    }
    if (result != FONT_FILE_OK) {
        free(font);
        return result;
    }
    *data = font;
    *size = font_size;
    return FONT_FILE_OK;
}
