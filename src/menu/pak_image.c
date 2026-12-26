/**
 * @file pak_image.c
 * @brief The contents of a Controller Pak in memory: list, add, and delete saves
 * @ingroup menu
 *
 * Page 0 has the ID four times. Then come the page tables of all banks, a copy of them, and two
 * pages with the list of saves. A table entry is the bank and page that follows, or one of LINK_*.
 */

#include <stdlib.h>
#include <string.h>

#include "pak_image.h"

#define LINK_END        (1)
#define LINK_FREE       (3)

#define LINK(bank, page)    (((bank) << 8) | (page))

typedef struct {
    const uint8_t *data;
    int banks;
    int reserved;       // first page of bank 0 that saves can use
} pak_t;

static const uint16_t id_offsets[] = { 0x20, 0x60, 0x80, 0xC0 };


static uint16_t read16 (const uint8_t *p) {
    return (p[0] << 8) | p[1];
}

static void write16 (uint8_t *p, uint16_t value) {
    p[0] = value >> 8;
    p[1] = value;
}

static uint16_t id_checksum (const uint8_t *id) {
    uint16_t sum = 0;
    for (int i = 0; i < 28; i += 2) {
        sum += read16(id + i);
    }
    return sum;
}

static const uint8_t *find_id (const uint8_t *data) {
    for (size_t i = 0; i < sizeof(id_offsets) / sizeof(id_offsets[0]); i++) {
        const uint8_t *id = data + id_offsets[i];
        uint16_t sum = id_checksum(id);
        // DexDrive dumps have a second checksum that is wrong in a known way.
        bool dexdrive = sum == 0x0101 && read16(id + 30) == 0xFEFD;
        if (read16(id + 28) == sum && (read16(id + 30) == (uint16_t)(0xFFF2 - sum) || dexdrive) &&
            id[26] >= 1 && id[26] <= PAK_MAX_BANKS) {
            return id;
        }
    }
    return NULL;
}

int pak_image_banks (const uint8_t *data) {
    const uint8_t *id = find_id(data);
    return id ? id[26] : 0;
}

const uint8_t *pak_image_serial (const uint8_t *data) {
    return find_id(data);
}

static int first_page (const pak_t *pak, int bank) {
    return bank == 0 ? pak->reserved : 1;
}

static uint8_t table_checksum (const pak_t *pak, const uint8_t *table, int bank) {
    uint8_t sum = 0;
    for (int i = first_page(pak, bank) * 2; i < PAK_PAGE_SIZE; i++) {
        sum += table[i];
    }
    return sum;
}

/** Table of a bank, from the second copy if the first is damaged. NULL if both are. */
static const uint8_t *get_table (const pak_t *pak, int bank) {
    for (int copy = 0; copy < 2; copy++) {
        const uint8_t *table = pak->data + ((1 + (copy * pak->banks) + bank) * PAK_PAGE_SIZE);
        if (table[1] == table_checksum(pak, table, bank)) {
            return table;
        }
    }
    return NULL;
}

static bool open_pak (pak_t *pak, const uint8_t *data) {
    pak->data = data;
    pak->banks = pak_image_banks(data);
    pak->reserved = PAK_HEADER_PAGES(pak->banks);
    for (int bank = 0; bank < pak->banks; bank++) {
        if (!get_table(pak, bank)) {
            return false;
        }
    }
    return pak->banks > 0;
}

static const uint8_t *get_header (const pak_t *pak, int index) {
    return pak->data + ((1 + (pak->banks * 2)) * PAK_PAGE_SIZE) + (index * PAK_NOTE_HEADER_SIZE);
}

static bool header_is_used (const uint8_t *header) {
    // The same test as in the games.
    return read16(header + 4) != 0 && (read16(header) | read16(header + 2)) != 0;
}

static bool link_is_page (const pak_t *pak, uint16_t link) {
    int bank = link >> 8;
    int page = link & 0xFF;
    return bank < pak->banks && page >= first_page(pak, bank) && page < PAK_BANK_PAGES;
}

/** Get the pages of a save, or -1 if the chain is broken. Up to max links are written. */
static int read_chain (const pak_t *pak, const uint8_t *header, uint16_t *links, int max) {
    int count = 0;
    uint16_t link = read16(header + 6);
    while (link != LINK_END) {
        if (!link_is_page(pak, link) || count >= pak->banks * PAK_BANK_PAGES) {
            return -1;
        }
        if (count < max) {
            links[count] = link;
        }
        count++;
        link = read16(get_table(pak, link >> 8) + ((link & 0xFF) * 2));
    }
    return count;
}

static size_t put_char (uint8_t c, char *out) {
    static const char symbols[] = "!\"#`*+,-./:=?@";
    static const uint8_t katakana[] = {
        2, 155, 156, 161, 163, 165, 167, 169, 195, 227, 229, 231, 242, 243, 162, 164, 166, 168, 170, 171, 173,
        175, 177, 179, 181, 183, 185, 187, 189, 191, 193, 196, 198, 200, 202, 203, 204, 205, 206, 207, 210, 213,
        216, 219, 222, 223, 224, 225, 226, 228, 230, 232, 233, 234, 235, 236, 237, 239, 172, 174, 176, 178, 180,
        182, 184, 186, 188, 190, 192, 194, 197, 199, 201, 208, 211, 214, 217, 220, 209, 212, 215, 218, 221,
    };
    if (c >= 0x10 && c <= 0x19) {
        *out = '0' + (c - 0x10);
    } else if (c >= 0x1A && c <= 0x33) {
        *out = 'A' + (c - 0x1A);
    } else if (c >= 0x34 && c <= 0x41) {
        *out = symbols[c - 0x34];
    } else if (c >= 0x42 && c < 0x42 + sizeof(katakana)) {
        uint16_t codepoint = 0x3000 + katakana[c - 0x42];
        out[0] = 0xE0 | (codepoint >> 12);
        out[1] = 0x80 | ((codepoint >> 6) & 0x3F);
        out[2] = 0x80 | (codepoint & 0x3F);
        return 3;
    } else {
        *out = ' ';
    }
    return 1;
}

static size_t put_text (const uint8_t *text, int length, char *out) {
    size_t size = 0;
    while (length > 0 && (text[length - 1] == 0 || text[length - 1] == 0x0F)) {
        length--;
    }
    for (int i = 0; i < length; i++) {
        size += put_char(text[i], out + size);
    }
    out[size] = '\0';
    return size;
}

void pak_note_header_describe (const uint8_t *header, pak_note_t *note) {
    for (int i = 0; i < 4; i++) {
        note->game_code[i] = (header[i] > ' ' && header[i] < 0x7F) ? header[i] : '-';
    }
    note->game_code[4] = '\0';

    // 16 characters, a dot, and 4 characters, at most 3 bytes each
    size_t size = put_text(header + 16, 16, note->name);
    if (put_text(header + 12, 4, note->name + size + 1) > 0) {
        note->name[size] = '.';
    }
}

bool pak_image_list (const uint8_t *data, pak_contents_t *contents) {
    memset(contents, 0, sizeof(*contents));
    pak_t pak;
    if (!open_pak(&pak, data)) {
        return false;
    }

    contents->banks = pak.banks;
    for (int bank = 0; bank < pak.banks; bank++) {
        const uint8_t *table = get_table(&pak, bank);
        for (int page = first_page(&pak, bank); page < PAK_BANK_PAGES; page++) {
            contents->total_pages++;
            contents->free_pages += read16(table + (page * 2)) == LINK_FREE;
        }
    }

    for (int i = 0; i < PAK_MAX_NOTES; i++) {
        const uint8_t *header = get_header(&pak, i);
        if (header_is_used(header)) {
            pak_note_t *note = &contents->notes[contents->count++];
            note->index = i;
            note->pages = read_chain(&pak, header, NULL, 0);
            pak_note_header_describe(header, note);
        }
    }
    return true;
}

static void write_checksums (uint8_t *data, const pak_t *pak) {
    for (int bank = 0; bank < pak->banks; bank++) {
        uint8_t *table = data + ((1 + bank) * PAK_PAGE_SIZE);
        table[0] = 0;
        table[1] = table_checksum(pak, table, bank);
        memcpy(table + (pak->banks * PAK_PAGE_SIZE), table, PAK_PAGE_SIZE);
    }
}

void pak_image_format (uint8_t *data, int banks, const uint8_t serial[24]) {
    memset(data, 0, banks * PAK_BANK_SIZE);

    uint8_t id[PAK_BLOCK_SIZE];
    memcpy(id, serial, 24);
    write16(id + 24, 1);
    write16(id + 26, banks << 8);
    uint16_t sum = id_checksum(id);
    write16(id + 28, sum);
    write16(id + 30, 0xFFF2 - sum);
    for (size_t i = 0; i < sizeof(id_offsets) / sizeof(id_offsets[0]); i++) {
        memcpy(data + id_offsets[i], id, sizeof(id));
    }

    pak_t pak = { .data = data, .banks = banks, .reserved = PAK_HEADER_PAGES(banks) };
    for (int bank = 0; bank < banks; bank++) {
        for (int page = first_page(&pak, bank); page < PAK_BANK_PAGES; page++) {
            write16(data + ((1 + bank) * PAK_PAGE_SIZE) + (page * 2), LINK_FREE);
        }
    }
    write_checksums(data, &pak);
}

/** Start with two good copies of the page tables. */
static bool open_for_change (pak_t *pak, uint8_t *data) {
    if (!open_pak(pak, data)) {
        return false;
    }
    for (int bank = 0; bank < pak->banks; bank++) {
        const uint8_t *good = get_table(pak, bank);
        memmove(data + ((1 + bank) * PAK_PAGE_SIZE), good, PAK_PAGE_SIZE);
    }
    write_checksums(data, pak);
    return true;
}

static uint8_t *link_entry (uint8_t *data, uint16_t link) {
    return data + ((1 + (link >> 8)) * PAK_PAGE_SIZE) + ((link & 0xFF) * 2);
}

bool pak_image_delete_note (uint8_t *data, int index) {
    pak_t pak;
    if (index < 0 || index >= PAK_MAX_NOTES || !open_for_change(&pak, data)) {
        return false;
    }

    int max = pak.banks * PAK_BANK_PAGES;
    bool *shared = calloc(pak.banks * 256, sizeof(bool));
    if (!shared) {
        return false;
    }

    // On a damaged pak two saves can share pages. Those stay with the other save.
    for (int i = 0; i < PAK_MAX_NOTES; i++) {
        const uint8_t *header = get_header(&pak, i);
        if (i != index && header_is_used(header)) {
            uint16_t link = read16(header + 6);
            for (int n = 0; n < max && link_is_page(&pak, link); n++) {
                shared[link] = true;
                link = read16(link_entry(data, link));
            }
        }
    }

    uint8_t *header = (uint8_t *)get_header(&pak, index);
    uint16_t link = read16(header + 6);
    for (int n = 0; n < max && link_is_page(&pak, link) && !shared[link]; n++) {
        uint8_t *entry = link_entry(data, link);
        link = read16(entry);
        write16(entry, LINK_FREE);
    }
    memset(header, 0, PAK_NOTE_HEADER_SIZE);
    write_checksums(data, &pak);

    free(shared);
    return true;
}

uint8_t *pak_image_extract_note (const uint8_t *data, int index, size_t *size) {
    pak_t pak;
    if (index < 0 || index >= PAK_MAX_NOTES || !open_pak(&pak, data)) {
        return NULL;
    }
    const uint8_t *header = get_header(&pak, index);
    int pages = header_is_used(header) ? read_chain(&pak, header, NULL, 0) : -1;
    if (pages <= 0) {
        return NULL;
    }

    uint16_t *links = malloc(pages * sizeof(uint16_t));
    uint8_t *note = malloc(PAK_NOTE_HEADER_SIZE + (pages * PAK_PAGE_SIZE));
    if (!links || !note) {
        free(links);
        free(note);
        return NULL;
    }
    read_chain(&pak, header, links, pages);
    memcpy(note, header, PAK_NOTE_HEADER_SIZE);
    write16(note + 6, 0);   // where it was on this pak means nothing elsewhere
    for (int i = 0; i < pages; i++) {
        size_t offset = ((links[i] >> 8) * PAK_BANK_SIZE) + ((links[i] & 0xFF) * PAK_PAGE_SIZE);
        memcpy(note + PAK_NOTE_HEADER_SIZE + (i * PAK_PAGE_SIZE), data + offset, PAK_PAGE_SIZE);
    }
    free(links);
    *size = PAK_NOTE_HEADER_SIZE + (pages * PAK_PAGE_SIZE);
    return note;
}

static bool is_same_note (const uint8_t *a, const uint8_t *b) {
    return memcmp(a, b, 6) == 0 && memcmp(a + 12, b + 12, 20) == 0;
}

bool pak_image_add_note (uint8_t *data, const uint8_t *note, size_t size) {
    pak_t pak;
    if (size <= PAK_NOTE_HEADER_SIZE || !open_pak(&pak, data)) {
        return false;
    }
    size_t length = size - PAK_NOTE_HEADER_SIZE;
    size_t pages = (length + PAK_PAGE_SIZE - 1) / PAK_PAGE_SIZE;

    uint8_t *before = malloc(PAK_HEADER_PAGES(pak.banks) * PAK_PAGE_SIZE);
    if (!before) {
        return false;
    }
    memcpy(before, data, PAK_HEADER_PAGES(pak.banks) * PAK_PAGE_SIZE);

    int index = -1;
    for (int i = 0; i < PAK_MAX_NOTES; i++) {
        const uint8_t *header = get_header(&pak, i);
        if (header_is_used(header) && is_same_note(header, note)) {
            pak_image_delete_note(data, i);
        }
        if (index < 0 && !header_is_used(header)) {
            index = i;
        }
    }

    pak_contents_t contents;
    if (index < 0 || !open_for_change(&pak, data) || !pak_image_list(data, &contents) ||
        pages > (size_t)contents.free_pages) {
        memcpy(data, before, PAK_HEADER_PAGES(pak.banks) * PAK_PAGE_SIZE);
        free(before);
        return false;
    }
    free(before);

    uint8_t *header = (uint8_t *)get_header(&pak, index);
    memcpy(header, note, PAK_NOTE_HEADER_SIZE);
    uint8_t *previous = header + 6;
    size_t done = 0;
    for (int bank = 0; bank < pak.banks; bank++) {
        for (int page = first_page(&pak, bank); page < PAK_BANK_PAGES && done < length; page++) {
            uint8_t *entry = link_entry(data, LINK(bank, page));
            if (read16(entry) != LINK_FREE) {
                continue;
            }
            uint8_t *target = data + (bank * PAK_BANK_SIZE) + (page * PAK_PAGE_SIZE);
            size_t chunk = length - done < PAK_PAGE_SIZE ? length - done : PAK_PAGE_SIZE;
            memset(target, 0, PAK_PAGE_SIZE);
            memcpy(target, note + PAK_NOTE_HEADER_SIZE + done, chunk);
            done += chunk;
            write16(previous, LINK(bank, page));
            previous = entry;
        }
    }
    write16(previous, LINK_END);
    write_checksums(data, &pak);
    return true;
}

bool pak_note_header_is_valid (const uint8_t *header) {
    for (int i = 0; i < 4; i++) {
        if (header[i] <= ' ' || header[i] >= 0x7F) {
            return false;
        }
    }
    return header_is_used(header) && read16(header + 6) == 0;
}

/** Read a code of `length` characters, or as hexadecimal if it is twice as long. */
static bool parse_code (const char *text, size_t text_length, uint8_t *out, size_t length) {
    if (text_length == length) {
        memcpy(out, text, length);
        return true;
    }
    for (size_t i = 0; i < length; i++) {
        char hex[3] = { text[i * 2], text[(i * 2) + 1], '\0' };
        char *end;
        out[i] = strtoul(hex, &end, 16);
        if (*end) {
            return false;
        }
    }
    return true;
}

static bool parse_text (const char *text, size_t text_length, uint8_t *out, int length) {
    while (text_length > 0) {
        int c = 0x0F;
        size_t size = 1;
        for (; c <= 0x94; c++) {
            char encoded[3];
            size = put_char(c, encoded);
            if (size <= text_length && memcmp(encoded, text, size) == 0) {
                break;
            }
        }
        if (c > 0x94) {
            // Older versions wrote an empty character in the middle of a name as 0x01.
            if (*text != 0x01) {
                return false;
            }
            c = 0;
            size = 1;
        }
        if (length-- <= 0) {
            return false;
        }
        *out++ = c;
        text += size;
        text_length -= size;
    }
    return true;
}

bool pak_note_header_parse (const char *text, uint8_t *header) {
    memset(header, 0, PAK_NOTE_HEADER_SIZE);
    const char *dot = strchr(text, '.');
    const char *dash = dot ? strchr(dot, '-') : NULL;
    if (!dash || (dot - text != 4 && dot - text != 8) || (dash - dot != 3 && dash - dot != 5)) {
        return false;
    }
    const char *name = dash + 1;
    const char *extension = strrchr(name, '.');
    size_t name_length = extension ? (size_t)(extension - name) : strlen(name);
    header[8] = 0x02;       // in use
    return name_length > 0 &&
        parse_code(text, dot - text, header, 4) &&
        parse_code(dot + 1, dash - dot - 1, header + 4, 2) &&
        parse_text(name, name_length, header + 16, 16) &&
        (!extension || parse_text(extension + 1, strlen(extension + 1), header + 12, 4)) &&
        header_is_used(header);
}
