/**
 * @file cheat_order.c
 * @brief Puts the cheats that people want at the top of the list
 * @ingroup menu
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cheat_list.h"

enum {
    LIVES,
    HEALTH,
    AMMO,
    TIME,
    MONEY,
    UNLOCK,
    LEVEL_SELECT,
    OTHER,
    NO_NAME,
    CANT_RUN,
    // Not groups, but words that say what a cheat does with lives, health, ammo, time and money
    GOOD,
    BAD,
};

/** What makes a cheat belong to a group. The first line that is in the name counts. An "s" may follow. */
static const struct {
    const char *text;
    uint8_t group;
} words[] = {
    { "level select", LEVEL_SELECT }, { "stage select", LEVEL_SELECT }, { "select any level", LEVEL_SELECT },
    { "unlock", UNLOCK }, { "unlocked", UNLOCK }, { "cheat menu", UNLOCK }, { "all cheat", UNLOCK },
    { "live", LIVES }, { "extra life", LIVES }, { "infinite life", LIVES }, { "infinite balloon", LIVES }, { "infinite continue", LIVES },
    { "invincible", HEALTH }, { "invincibility", HEALTH }, { "invulnerable", HEALTH }, { "invulnerability", HEALTH },
    { "god mode", HEALTH }, { "no damage", HEALTH }, { "never die", HEALTH }, { "health", HEALTH }, { "energy", HEALTH },
    { "heart", HEALTH }, { "armor", HEALTH }, { "shield", HEALTH }, { "life", HEALTH }, { "hp", HEALTH },
    { "ammo", AMMO }, { "ammunition", AMMO }, { "bullet", AMMO }, { "missile", AMMO }, { "grenade", AMMO }, { "bomb", AMMO },
    { "all weapon", AMMO }, { "all gun", AMMO }, { "no reload", AMMO }, { "never reload", AMMO },
    { "time", TIME }, { "timer", TIME }, { "clock", TIME },
    { "money", MONEY }, { "cash", MONEY }, { "coin", MONEY }, { "gold", MONEY }, { "credit", MONEY }, { "rupee", MONEY },
    { "all level", UNLOCK }, { "all stage", UNLOCK }, { "all track", UNLOCK }, { "all course", UNLOCK }, { "all mission", UNLOCK },
    { "all character", UNLOCK }, { "all player", UNLOCK }, { "all team", UNLOCK }, { "all car", UNLOCK }, { "all vehicle", UNLOCK },
    { "all item", UNLOCK }, { "all equipment", UNLOCK }, { "all badge", UNLOCK }, { "all key", UNLOCK }, { "all star", UNLOCK }, { "all door", UNLOCK },

    { "infinite", GOOD }, { "inf", GOOD }, { "unlimited", GOOD }, { "endless", GOOD }, { "max", GOOD }, { "maximum", GOOD },
    { "full", GOOD }, { "always", GOOD }, { "never", GOOD }, { "all", GOOD }, { "extra", GOOD }, { "stop", GOOD }, { "freeze", GOOD },
    { "99", GOOD }, { "999", GOOD }, { "invincible", GOOD }, { "invincibility", GOOD }, { "invulnerable", GOOD }, { "invulnerability", GOOD },
    { "god mode", GOOD }, { "no damage", GOOD }, { "no reload", GOOD }, { "no time limit", GOOD },

    { "enemy", BAD }, { "enemie", BAD }, { "opponent", BAD }, { "cpu", BAD }, { "low", BAD }, { "modifier", BAD }, { "disable", BAD }, { "zero", BAD }, { "always the", BAD }, { "always 0", BAD }, { "always 1", BAD },
    { "no health", BAD }, { "no energy", BAD }, { "no ammo", BAD }, { "no live", BAD }, { "no life", BAD }, { "no time left", BAD },
};
#define WORD_COUNT (int)(sizeof(words) / sizeof(words[0]))

static bool is_letter (char c) {
    return isalnum((unsigned char)c) || (unsigned char)c >= 0x80;
}

static bool starts_with_word (const char *text, const char *word) {
    size_t length = strlen(word);
    if (strncasecmp(text, word, length) != 0) {
        return false;
    }
    text += length;
    text += *text == 's' || *text == 'S';
    return !is_letter(*text);
}

static uint8_t get_group (const char *name) {
    int first = WORD_COUNT;
    bool good = false, bad = false;
    for (const char *p = name; *p; p++) {
        if (!is_letter(*p) || (p > name && is_letter(p[-1]))) {
            continue;
        }
        char letter = tolower((unsigned char)*p);
        for (int i = 0; i < WORD_COUNT; i++) {
            if (words[i].text[0] != letter || !starts_with_word(p, words[i].text)) {
                continue;
            }
            good = good || words[i].group == GOOD;
            bad = bad || words[i].group == BAD;
            if (words[i].group < OTHER && i < first) {
                first = i;
            }
        }
    }
    uint8_t group = first < WORD_COUNT ? words[first].group : OTHER;
    return group == UNLOCK || group == LEVEL_SELECT || (good && !bad) ? group : OTHER;
}

/** Some names start with quotes, or are what is left of a longer list of codes. */
static const char *skip_signs (const char *name) {
    const char *p = name;
    while (*p && !is_letter(*p)) {
        p++;
    }
    return *p ? p : name;
}

static bool is_only_code (const char *name) {
    return strspn(skip_signs(name), "0123456789ABCDEFabcdef") == 8;
}

/** A to Z, with 2 before 10. */
static int compare_names (const char *a, const char *b) {
    a = skip_signs(a);
    b = skip_signs(b);
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            char *end_a, *end_b;
            unsigned long x = strtoul(a, &end_a, 10), y = strtoul(b, &end_b, 10);
            if (x != y) {
                return x < y ? -1 : 1;
            }
            a = end_a;
            b = end_b;
        } else {
            int difference = tolower((unsigned char)*a) - tolower((unsigned char)*b);
            if (difference != 0) {
                return difference;
            }
            a++;
            b++;
        }
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int compare (const void *a, const void *b) {
    const cheat_t *x = a, *y = b;
    if (x->group != y->group) {
        return x->group - y->group;
    }
    int order = compare_names(x->name, y->name);
    if (order != 0) {
        return order;
    }
    return x->id < y->id ? -1 : x->id > y->id;
}

void cheat_list_sort (cheat_list_t *list) {
    for (int i = 0; i < list->count; i++) {
        cheat_t *cheat = &list->cheats[i];
        cheat->group = cheat->size < 0 ? CANT_RUN : cheat->unnamed || is_only_code(cheat->name) ? NO_NAME : get_group(cheat->name);
    }
    qsort(list->cheats, list->count, sizeof(*list->cheats), compare);

    // Many files have the same cheat twice.
    int count = 0;
    for (int i = 0; i < list->count; i++) {
        cheat_t cheat = list->cheats[i];
        if (count > 0 && list->cheats[count - 1].id == cheat.id) {
            list->cheats[count - 1].on |= cheat.on;
        } else {
            list->cheats[count++] = cheat;
        }
    }
    list->count = count;

    for (int i = 0, next; i < count; i = next) {
        next = i + 1;
        while (next < count && next - i < UINT8_MAX && strcasecmp(list->cheats[next].name, list->cheats[i].name) == 0) {
            next++;
        }
        for (int j = i; j < next; j++) {
            list->cheats[j].same_name = next - i;
            list->cheats[j].same_name_number = j - i + 1;
        }
    }

    int on = 0;
    for (int i = 0; i < list->count; i++) {
        cheat_t cheat = list->cheats[i];
        if (cheat.on) {
            memmove(&list->cheats[on + 1], &list->cheats[on], (i - on) * sizeof(cheat));
            list->cheats[on++] = cheat;
        }
    }
}
