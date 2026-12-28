/**
 * @file pak_file_name.c
 * @brief What to call a Controller Pak file on the screen
 * @ingroup menu
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "pak_file_name.h"
#include "../utils/text_scan.h"

/** Games write their names in capitals. These stay like that. */
static bool stays_upper (const char *word, size_t length) {
    static const char *words[] = {
        "II", "III", "IV", "VI", "VII", "VIII", "IX", "XI",
        "NBA", "NFL", "NHL", "MLB", "WCW", "WWF", "NWO", "ECW", "FIFA", "ISS", "PGA", "GT", "USA", "BMX",
    };
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
        if (strlen(words[i]) == length && strncmp(words[i], word, length) == 0) {
            return true;
        }
    }
    return length < 2 || strcspn(word, "0123456789") < length;
}

static void make_readable (char *text) {
    while (*text) {
        size_t length = 0;
        while (isalnum((unsigned char)text[length]) || text[length] == '\'') {
            length++;
        }
        if (!stays_upper(text, length)) {
            for (size_t i = 1; i < length; i++) {
                text[i] = tolower((unsigned char)text[i]);
            }
        }
        text += length > 0 ? length : 1;
    }
}

void pak_file_name_split (const char *file_name, char *title, size_t size, struct tm *when) {
    int year, month, day, hour, minute, start = 0;
    *when = (struct tm) { 0 };
    int found = text_scan(file_name, "%*s %4d-%2d-%2d %2d.%2d %n", &year, &month, &day, &hour, &minute, &start);
    bool is_backup = found == 5 && start > 0 && month >= 1 && month <= 12 && day >= 1 && day <= 31 && hour < 24 && minute < 60;
    if (is_backup) {
        *when = (struct tm) { .tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_min = minute };
    }

    if (is_backup && file_name[start] == '.') {
        snprintf(title, size, "Controller Pak");
        return;
    }

    const char *name = is_backup ? file_name + start : file_name;
    const char *extension = strrchr(name, '.');
    int length = extension && extension > name ? extension - name : (int)strlen(name);
    if (!is_backup) {
        snprintf(title, size, "%.*s", length, name);
        return;
    }

    int more = 0, end = 0;
    const char *plus = strstr(name, " +");
    if (plus && text_scan(plus, " +%d%n", &more, &end) == 1) {
        char what[64];
        snprintf(what, sizeof(what), "%.*s", (int)(plus - name), name);
        make_readable(what);
        snprintf(title, size, "%s and %d more%.*s", what, more, (int)(name + length - plus - end), plus + end);
    } else {
        snprintf(title, size, "%.*s", length, name);
        make_readable(title);
    }
}
