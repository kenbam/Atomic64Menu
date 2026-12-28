// text_scan and date_text against sscanf and strftime, with the forms that the menu uses.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils/date_text.c"
#include "utils/text_scan.c"

#pragma GCC diagnostic ignored "-Wformat-nonliteral"

static const char *const FORMATS[] = {
    " %d.", "%*s %4d-%2d-%2d %2d.%2d %n", " +%d%n", "%x %u", "%x %u %ld", "%lx %lu", "%lx %lu %lld", "%ld %u %d%n", "%lld %lu %d%n",
    "recent_%u_%15s", "%*s %u %lu%n", "%*s %lu %llu%n", "%7[A-Z]%n", "%7s %23s %d %d", "%2x", " name = %255[^\r\n]",
    "%*u %4d-%2d-%2d %2d%2d ", "%*u %4d%2d%2d %2d%2d ",
};
#define FORMATS_COUNT (sizeof(FORMATS) / sizeof(FORMATS[0]))

// One text or more that each form reads completely
static const char *const TEXTS[] = {
    "", " ", "\t\r\n", "-", "+", "-1", "+7", " 12.", "007.", "12", "4294967295 4294967296", "-2147483649 2147483648 9223372036854775807",
    "99999999999999999999999999999999999999999999999999999 1 2", "-99999999999999999999999999999 5 6", "1.5", "12abc 34", "a b c",
    "backup 2026-12-05 04.03 all.pak", "backup 2026-1-5 4.3 +2.mpk", "backup 2026-12-05 04.03", " +3.mpk", " + 12 x",
    "deadbeef 3600 1766900000", "DEADBEEF 0 0", "1766900000 3600 1 ID-ABCD", "1766900000 3600 0  leading space", "recent_0_duration",
    "recent_4_ended_at", "recent_99999999999_x", "recent_-1_duration", "recent__duration", "2026-12 5 7200 ID", "START+A", "ABCDEFGHIJ", "a+B",
    "press A+B 3 100", "wait 60", "shot averylongnameforapicturethatdoesnotfit 1", "7f", "zz", "f", "name=Zelda", "name = Zelda = 2\r\n",
    " name =\r\n", "name = ", "007 2026-12-05 0403 AB12.sav", "1007 20261205 0403 AB12.sav", "007 no date AB12.sav", "007 2026-12-05", "\xff\xfe\x80",
    "0x", "0x 0x", "0xg 1", "-0x", "1 0x", "a 0x 0x",
};
#define TEXTS_COUNT (sizeof(TEXTS) / sizeof(TEXTS[0]))

static void compare (const char *format, const char *text) {
    static _Alignas(8) char wanted[6][304], found[6][304];
    memset(wanted, 0x55, sizeof(wanted));
    memset(found, 0x55, sizeof(found));
    int count = sscanf(text, format, wanted[0], wanted[1], wanted[2], wanted[3], wanted[4], wanted[5]);
    char *copy = strdup(text);      // Exactly as long as the text, so that reading past its end is found
    int own = text_scan(copy, format, found[0], found[1], found[2], found[3], found[4], found[5]);
    free(copy);
    // The C libraries don't agree about 0x without a digit behind it. It only has to stay inside the text.
    if (strstr(text, "0x") || strstr(text, "0X")) {
        return;
    }
    if (own != (count < 0 ? 0 : count) || memcmp(wanted, found, sizeof(wanted)) != 0) {
        printf("\"%s\" with \"%s\": %d values, wanted %d\n", text, format, own, count);
        exit(1);
    }
}

static void test_scan (void) {
    for (size_t f = 0; f < FORMATS_COUNT; f++) {
        for (size_t t = 0; t < TEXTS_COUNT; t++) {
            compare(FORMATS[f], TEXTS[t]);
        }
        // Damaged lines: each text cut off, with one character changed or one too many
        srand(1);
        for (int i = 0; i < 20000; i++) {
            char text[260];
            strcpy(text, TEXTS[rand() % TEXTS_COUNT]);
            size_t length = strlen(text);
            for (int changes = rand() % 4; changes > 0; changes--) {
                static const char SIGNS[] = "0123456789 -+._=x\tAfZz\r\n\x80\xff";
                size_t at = length ? rand() % length : 0;
                char c = SIGNS[rand() % (sizeof(SIGNS) - 1)];
                switch (rand() % 3) {
                    case 0: text[at] = '\0'; break;
                    case 1: if (length) text[at] = c; break;
                    case 2: memmove(text + at + 1, text + at, length - at + 1); text[at] = c; break;
                }
                length = strlen(text);
            }
            compare(FORMATS[f], text);
        }
    }
    char name[300], line[400];
    memset(name, 'A', sizeof(name));
    snprintf(line, sizeof(line), "name = %.299s", name);
    compare(" name = %255[^\r\n]", line);
}

/** With buffers of `size` to 32 letters. */
static void compare_date (const struct tm *when, size_t size) {
    static const char *const DATES[] = { " %Y-%m-%d %H.%M", "%Y%m%d %H%M", "%Y-%m-%d %H%M", "%Y-%m", "%b", ", %B ", "Came out in %B" };
    for (size_t i = 0; i < sizeof(DATES) / sizeof(DATES[0]); i++) {
        for (size_t room = size; room <= 32; room++) {
            char wanted[32], found[32];
            size_t length = strftime(wanted, room, DATES[i], when);
            assert(date_text(found, room, DATES[i], when) == length);
            assert(strcmp(found, length ? wanted : "") == 0);
        }
    }
}

static void test_dates (void) {
    setenv("TZ", "UTC", 1);
    // Every day from 1970 on, with the last and the first minute of each year
    for (time_t day = 0; day < 140 * 366; day++) {
        time_t at = (day * 86400) + ((day * 7919) % 86400);
        compare_date(gmtime(&at), 32);
    }
    for (int year = 70; year < 210; year++) {
        compare_date(&(struct tm) { .tm_year = year, .tm_mon = 11, .tm_mday = 31, .tm_hour = 23, .tm_min = 59, .tm_sec = 59 }, 1);
        compare_date(&(struct tm) { .tm_year = year, .tm_mon = 0, .tm_mday = 1 }, 1);
    }
    // A clock that was never set
    compare_date(&(struct tm) { 0 }, 1);
    compare_date(&(struct tm) { .tm_mday = 1 }, 1);
    // The C library would read past its month names here.
    char text[8];
    assert(date_text(text, sizeof(text), "%b", &(struct tm) { .tm_mon = 12 }) == 1);
    assert(date_text(text, sizeof(text), "%b", &(struct tm) { .tm_mon = -1 }) == 1);
}

int main (void) {
    test_scan();
    test_dates();
    return 0;
}
