#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font_file.c"

#define FONT_PATH   "/tmp/test_font_file.font64"
#define GLYPHS      (4)
#define SPRITE      (240)
#define PIXELS      (16 * 8 / 2)
#define FONT_SIZE   (SPRITE + 8 + PIXELS + 128)

static void put16 (uint8_t *data, uint32_t value) {
    data[0] = value >> 8;
    data[1] = value;
}

static void put32 (uint8_t *data, uint32_t value) {
    put16(data, value >> 16);
    put16(data + 2, value);
}

/** The letters A to C, and one more far away in the hash table */
static void make_font (uint8_t font[FONT_SIZE]) {
    memset(font, 0, FONT_SIZE);
    memcpy(font, "FNT\x0B", 4);
    static const int header[] = { 0, 12, 10, -3, 1, 6, 3, 1 << 16, 2, GLYPHS, 1, 2, 1 };
    for (int i = 0; i < 13; i++) {
        put32(&font[4 + (i * 4)], header[i]);
    }
    static const int offsets[] = { 100, 136, 160, 192, 208, 224, 56 };
    for (int i = 0; i < 7; i++) {
        put32(&font[72 + (i * 4)], offsets[i]);
    }
    static const int ranges[] = { 'A', 3, 0, 0x2026, 1, -1 };
    for (int i = 0; i < 6; i++) {
        put32(&font[100 + (i * 4)], ranges[i]);
    }
    put16(&font[126], 3);
    static const int sparse[] = { 5, 1, 1, 124, 126 };
    for (int i = 0; i < 5; i++) {
        put32(&font[136 + (i * 4)], sparse[i]);
    }
    for (int i = 0; i < GLYPHS; i++) {
        memcpy(&font[160 + (i * 8)], (uint8_t[]) { 5, 0, -7, 4, 0, i * 4, 1, 0 }, 8);
    }
    put16(&font[192], 1);
    put16(&font[194], 1);
    put32(&font[208], SPRITE);
    put32(&font[212], FONT_SIZE - SPRITE);
    put16(&font[SPRITE], 16);
    put16(&font[SPRITE + 2], 8);
    font[SPRITE + 5] = 0x80 | 16;
    uint8_t *extra = &font[SPRITE + 8 + PIXELS];
    put16(&extra[0], 128);
    put16(&extra[2], 6);
    put16(&extra[64], 0x20);
}

static font_file_result_t load (const uint8_t *data, size_t size, void **font, size_t *font_size) {
    FILE *file = fopen(FONT_PATH, "wb");
    assert(file && fwrite(data, 1, size, file) == size && fclose(file) == 0);
    return font_file_load(FONT_PATH, font, font_size);
}

/** Reads what libdragon reads. The sanitizer finds what is not in the file. */
static uint32_t use_font (const uint8_t *font) {
    uint32_t sum = 0;
    uint32_t glyphs = get32(&font[40]);
    for (uint32_t i = 0; i < get32(&font[36]); i++) {
        const uint8_t *range = &font[get32(&font[72]) + (i * 12)];
        int32_t first = get32(&range[8]);
        if (first >= 0) {
            sum += font[get32(&font[80]) + ((first + get32(&range[4]) - 1) * 8)];
        } else {
            const uint8_t *sparse = &font[get32(&font[76])];
            sum += font[get32(&sparse[12]) + (get32(&sparse[4]) * 2) - 1] + font[get32(&sparse[16]) + (get32(&sparse[8]) * 2) - 1];
        }
    }
    for (uint32_t i = 0; i < glyphs; i++) {
        const uint8_t *glyph = &font[get32(&font[80]) + (i * 8)];
        const uint8_t *atlas = &font[get32(&font[88]) + ((glyph[7] >> 2) * 12)];
        const uint8_t *sprite = &font[get32(atlas)];
        int right = glyph[5] + (int8_t)glyph[3] - (int8_t)glyph[1], bottom = glyph[6] + (int8_t)glyph[4] - (int8_t)glyph[2];
        int bits = 4 << (sprite[5] & 3);
        if (right > 0 && bottom > 0) {
            sum += sprite[8 + ((bottom - 1) * ((get16(sprite) * bits + 7) / 8)) + (((right * bits) + 7) / 8) - 1];
        }
        if (get32(&font[84])) {
            const uint8_t *kerning = &font[get32(&font[84]) + (i * 4)];
            if (get16(kerning)) {
                sum += font[get32(&font[92]) + (get16(&kerning[2]) * 3) + 2];
            }
        }
    }
    return sum;
}

/** Only literals. The last length is always one that goes on. */
static size_t pack (const uint8_t *data, size_t size, uint8_t *packed) {
    size_t length = 0;
    uint8_t body[2048];
    size_t used = 0;
    body[used++] = 0xF0;
    size_t rest = size - 15;
    for (; rest >= 255; rest -= 255) {
        body[used++] = 255;
    }
    body[used++] = rest;
    memcpy(&body[used], data, size);
    used += size;
    memcpy(packed, "DCA5\x10", 5);
    length = 5;
    uint32_t numbers[] = { used, size, 16 };
    for (int i = 0; i < 3; i++) {
        uint32_t number = numbers[i];
        for (; number >= 0x80; number >>= 7) {
            packed[length++] = number | 0x80;
        }
        packed[length++] = number;
    }
    length += length & 1;
    memcpy(&packed[length], body, used);
    return length + used;
}

static void expect (const uint8_t *data, size_t size, font_file_result_t expected) {
    void *font = NULL;
    size_t font_size = 0;
    assert(load(data, size, &font, &font_size) == expected);
    assert((font != NULL) == (expected == FONT_FILE_OK));
    free(font);
}

static void test_good_font (void) {
    uint8_t font[FONT_SIZE], packed[2048];
    make_font(font);
    expect(font, sizeof(font), FONT_FILE_OK);
    size_t size = pack(font, sizeof(font), packed);
    void *unpacked;
    size_t unpacked_size;
    assert(load(packed, size, &unpacked, &unpacked_size) == FONT_FILE_OK);
    assert(unpacked_size == sizeof(font) && memcmp(unpacked, font, sizeof(font)) == 0);
    free(unpacked);
}

static void test_copies (void) {
    // "abc", then 9 bytes from 3 before, then "z"
    static const uint8_t packed[] = { 0x35, 'a', 'b', 'c', 3, 0, 0x10, 'z' };
    uint8_t out[13];
    assert(unpack((bytes_t) { packed, sizeof(packed) }, out, sizeof(out)) && memcmp(out, "abcabcabcabcz", 13) == 0);
    assert(!unpack((bytes_t) { packed, sizeof(packed) }, out, 12));
    static const uint8_t too_far[] = { 0x35, 'a', 'b', 'c', 4, 0, 0x10, 'z' };
    assert(!unpack((bytes_t) { too_far, sizeof(too_far) }, out, sizeof(out)));
    static const uint8_t endless[] = { 0xF0, 255, 255 };
    assert(!unpack((bytes_t) { endless, sizeof(endless) }, out, sizeof(out)));
}

static void test_missing_and_short (void) {
    void *font = NULL;
    size_t size;
    remove(FONT_PATH);
    assert(font_file_load(FONT_PATH, &font, &size) == FONT_FILE_MISSING && !font);
    uint8_t data[FONT_SIZE], packed[2048];
    make_font(data);
    size_t packed_size = pack(data, sizeof(data), packed);
    for (size_t length = 0; length < sizeof(data); length++) {
        expect(data, length, FONT_FILE_BAD);
    }
    for (size_t length = 0; length < packed_size; length++) {
        expect(packed, length, FONT_FILE_BAD);
    }
}

/** Each of these stopped the menu or made it read somewhere else. */
static void test_bad_numbers (void) {
    static const struct { int offset; uint32_t value; } changes[] = {
        { 4, 5 }, { 12, 1000 }, { 12, 0 }, { 8, -32 }, { 16, 500 }, { 28, 9 }, { 28, 0 }, { 32, 0 }, { 32, 0x7FFF0000 }, { 36, 0 }, { 36, 100000 }, { 40, 0 }, { 40, 40000 }, { 40, 1000 },
        { 44, 0 }, { 44, 60 }, { 48, 1000 }, { 48, 1 }, { 64, 0x80001000 }, { 72, 0xFFFFFFF0 }, { 76, 0 }, { 76, 1000 }, { 80, 0 }, { 84, 1000 },
        { 88, 1000 }, { 92, 1000 }, { 104, 5 }, { 104, 0xFFFFFFFF }, { 124, 9 }, { 140, 0 }, { 144, 0 }, { 144, 0x80000000 }, { 160, 0x0508F904 },
        { 164, 0x000E0100 }, { 164, 0x00000104 }, { 192, 0x00010002 }, { 208, 241 }, { 208, 0xFFFFFF00 }, { 212, 100 }, { 212, 1000 },
        { SPRITE, 0 }, { SPRITE, 0x01000100 }, { SPRITE + 4, 0x00820000 }, { SPRITE + 4, 0x00100000 }, { SPRITE + 8 + PIXELS, 0x00800005 },
        { SPRITE + 8 + PIXELS + 8, 0x00080008 }, { SPRITE + 8 + PIXELS + 64, 0x00290000 },
    };
    for (size_t i = 0; i < sizeof(changes) / sizeof(changes[0]); i++) {
        uint8_t font[FONT_SIZE];
        make_font(font);
        put32(&font[changes[i].offset], changes[i].value);
        void *loaded = NULL;
        size_t size;
        if (load(font, sizeof(font), &loaded, &size) != FONT_FILE_BAD) {
            printf("change %zu at %d is not found\n", i, changes[i].offset);
            abort();
        }
    }
}

/** Each row takes whole pieces of 8 bytes of the texture memory: 34 pixels of 4 bits take 24. */
static void test_texture_memory (void) {
    for (int height = 170; height <= 171; height++) {
        uint8_t font[4096] = {0};
        make_font(font);
        memset(&font[SPRITE + 8], 0, FONT_SIZE - SPRITE - 8);
        int pixels = ((17 * height) + 7) & ~7;
        put16(&font[SPRITE], 34);
        put16(&font[SPRITE + 2], height);
        put16(&font[SPRITE + 8 + pixels + 2], 6);
        put16(&font[SPRITE + 8 + pixels + 64], 0x20);
        put32(&font[212], 8 + pixels + 128);
        expect(font, SPRITE + 8 + pixels + 128, height == 170 ? FONT_FILE_OK : FONT_FILE_BAD);
    }
}

/** Good fonts have these. */
static void test_odd_numbers (void) {
    static const struct { int offset; uint32_t value; } numbers[] = { { 16, 1 }, { 24, 5000 } };
    for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++) {
        uint8_t font[FONT_SIZE] = {0};
        make_font(font);
        put32(&font[numbers[i].offset], numbers[i].value);
        expect(font, FONT_SIZE, FONT_FILE_OK);
    }
    uint8_t font[FONT_SIZE] = {0};
    make_font(font);
    put32(&font[8], -32);
    put32(&font[84], 0);        // No kerning
    expect(font, FONT_SIZE, FONT_FILE_OK);
}

static void test_random_damage (const uint8_t *data, size_t size, int rounds) {
    uint8_t *damaged = malloc(size);
    int usable = 0;
    volatile uint32_t sum = 0;
    for (int round = 0; round < rounds; round++) {
        memcpy(damaged, data, size);
        size_t range = rand() % 3 && size > 1000 ? 1000 : size;
        for (int i = rand() % 4; i >= 0; i--) {
            damaged[rand() % range] = rand() % 4 ? rand() : 255 * (rand() % 2);
        }
        void *font = NULL;
        size_t font_size, length = rand() % 8 ? size : rand() % size;
        if (load(damaged, length, &font, &font_size) == FONT_FILE_OK) {
            sum += use_font(font);
            usable++;
        }
        free(font);
    }
    printf("%zu bytes: %d of %d damaged fonts can be used\n", size, usable, rounds);
    free(damaged);
}

int main (int argc, char **argv) {
    setbuf(stdout, NULL);
    // For fonts made with mkfont: test_font_file FILE...
    for (int i = 1; i < argc; i++) {
        void *font = NULL;
        size_t size;
        font_file_result_t result = font_file_load(argv[i], &font, &size);
        printf("%s: %d\n", argv[i], result);
        free(font);
        FILE *file = fopen(argv[i], "rb");
        static uint8_t data[MAX_SIZE];
        size = fread(data, 1, sizeof(data), file);
        fclose(file);
        test_random_damage(data, size, 300);
    }
    test_good_font();
    test_copies();
    test_missing_and_short();
    test_bad_numbers();
    test_texture_memory();
    test_odd_numbers();
    uint8_t font[FONT_SIZE], packed[2048];
    make_font(font);
    size_t packed_size = pack(font, sizeof(font), packed);
    test_random_damage(font, sizeof(font), 20000);
    test_random_damage(packed, packed_size, 20000);
    remove(FONT_PATH);
    return 0;
}
