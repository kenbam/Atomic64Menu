/**
 * @file damage.c
 * @brief Finding the parts of a picture that changed
 * @ingroup menu
 */

#include <stddef.h>
#include <string.h>

#include "damage.h"

#define EXTRA_PIXELS    (2000)      // What setting up another area costs, about
#define CUT_PIXELS_MIN  (6000)      // For less, drawing twice is faster than another area
#define BANDS_MAX       (DAMAGE_AREAS_MAX / 2)
#define BAND_EXTRA_PIXELS   (400)

static int size (const area_t *area) {
    return (area->x1 - area->x0) * (area->y1 - area->y0);
}

area_t area_join (const area_t *a, const area_t *b) {
    return (area_t) {
        .x0 = a->x0 < b->x0 ? a->x0 : b->x0,
        .y0 = a->y0 < b->y0 ? a->y0 : b->y0,
        .x1 = a->x1 > b->x1 ? a->x1 : b->x1,
        .y1 = a->y1 > b->y1 ? a->y1 : b->y1,
    };
}

bool area_intersect (area_t *area, const area_t *other) {
    area->x0 = area->x0 > other->x0 ? area->x0 : other->x0;
    area->y0 = area->y0 > other->y0 ? area->y0 : other->y0;
    area->x1 = area->x1 < other->x1 ? area->x1 : other->x1;
    area->y1 = area->y1 < other->y1 ? area->y1 : other->y1;
    return area->x0 < area->x1 && area->y0 < area->y1;
}

void damage_add (damage_t *damage, area_t area) {
    while (true) {
        int best = -1;
        int best_extra = 0;
        for (int i = 0; i < damage->count; i++) {
            area_t joined = area_join(&damage->areas[i], &area);
            int extra = size(&joined) - size(&damage->areas[i]) - size(&area);
            if (best < 0 || extra < best_extra) {
                best = i;
                best_extra = extra;
            }
        }
        if (best < 0 || (best_extra > EXTRA_PIXELS && damage->count < DAMAGE_AREAS_MAX)) {
            damage->areas[damage->count++] = area;
            return;
        }
        // The larger area may now be close to another one.
        area = area_join(&damage->areas[best], &area);
        damage->areas[best] = damage->areas[--damage->count];
    }
}

static bool is_same (const drawn_t *a, const drawn_t *b) {
    return a->hash == b->hash && a->area.x0 == b->area.x0 && a->area.y0 == b->area.y0 &&
        a->area.x1 == b->area.x1 && a->area.y1 == b->area.y1;
}

static int find (const drawn_t *wanted, const drawn_t *list, int first, int count) {
    for (int i = first; i < count; i++) {
        if (is_same(wanted, &list[i])) {
            return i;
        }
    }
    return -1;
}

/** Where areas overlap, everything is drawn more than once. Join two when that is more work than all pixels around both. */
static bool join_overlapping (damage_t *damage) {
    for (int i = 0; i < damage->count; i++) {
        for (int j = i + 1; j < damage->count; j++) {
            const area_t joined = area_join(&damage->areas[i], &damage->areas[j]);
            int pixels = 0, others = 0;
            area_t kept[DAMAGE_AREAS_MAX];
            for (int k = 0; k < damage->count; k++) {
                const area_t *area = &damage->areas[k], around = area_join(&joined, area);
                if (size(&around) == size(&joined)) {
                    pixels += size(area) + EXTRA_PIXELS;
                } else {
                    kept[others++] = *area;
                }
            }
            if (size(&joined) + EXTRA_PIXELS <= pixels) {
                kept[others++] = joined;
                memcpy(damage->areas, kept, others * sizeof(*kept));
                damage->count = others;
                return true;
            }
        }
    }
    return false;
}

/** What is left of an area without the other one: above, below, left and right of it. */
static int cut (const area_t *area, const area_t *other, area_t pieces[4]) {
    area_t both = *other;
    if (!area_intersect(&both, area)) {
        return -1;
    }
    const area_t around[4] = {
        { area->x0, area->y0, area->x1, both.y0 }, { area->x0, both.y1, area->x1, area->y1 },
        { area->x0, both.y0, both.x0, both.y1 }, { both.x1, both.y0, area->x1, both.y1 },
    };
    int count = 0;
    for (int i = 0; i < 4; i++) {
        if (around[i].x0 < around[i].x1 && around[i].y0 < around[i].y1) {
            pieces[count++] = around[i];
        }
    }
    return count;
}

/** Two areas that are left can still overlap at a corner or cross each other. Draw that part once. */
static bool cut_overlapping (damage_t *damage) {
    for (int i = 0; i < damage->count; i++) {
        for (int j = 0; j < damage->count; j++) {
            area_t pieces[4], both = damage->areas[i];
            int count = i == j ? -1 : cut(&damage->areas[j], &damage->areas[i], pieces);
            if (count < 0 || count > 2 || damage->count - 1 + count > DAMAGE_AREAS_MAX) {
                continue;
            }
            area_intersect(&both, &damage->areas[j]);
            if (count == 2 && size(&both) < CUT_PIXELS_MIN) {
                continue;
            }
            damage->areas[j] = damage->areas[--damage->count];
            memcpy(&damage->areas[damage->count], pieces, count * sizeof(*pieces));
            damage->count += count;
            return true;
        }
    }
    return false;
}

void damage_find (damage_t *damage, const drawn_t *before, int before_count, const drawn_t *after, int after_count) {
    // What is left out of the damage is in both lists in the same order, so it gives the same pixels.
    int i = 0, j = 0;
    while (i < before_count && j < after_count) {
        if (is_same(&before[i], &after[j])) {
            i++;
            j++;
            continue;
        }
        int in_before = find(&after[j], before, i + 1, before_count);
        int in_after = find(&before[i], after, j + 1, after_count);
        if (in_before >= 0 && (in_after < 0 || in_before - i <= in_after - j)) {
            while (i < in_before) {
                damage_add(damage, before[i++].area);
            }
        } else if (in_after >= 0) {
            while (j < in_after) {
                damage_add(damage, after[j++].area);
            }
        } else {
            damage_add(damage, before[i++].area);
            damage_add(damage, after[j++].area);
        }
    }
    while (i < before_count) {
        damage_add(damage, before[i++].area);
    }
    while (j < after_count) {
        damage_add(damage, after[j++].area);
    }
    while (join_overlapping(damage));
    while (cut_overlapping(damage));
}

/** A part of the height, where everything from x0 up to x1 is covered. */
typedef struct {
    int y0, y1, x0, x1;
} band_t;

static void add_band (band_t *bands, int *count, band_t band) {
    band_t *last = *count > 0 ? &bands[*count - 1] : NULL;
    if (last) {
        int x0 = band.x0 > last->x0 ? band.x0 : last->x0, x1 = band.x1 < last->x1 ? band.x1 : last->x1;
        x1 = x1 > x0 ? x1 : x0;
        int extra = ((last->x1 - last->x0 - (x1 - x0)) * (last->y1 - last->y0)) + ((band.x1 - band.x0 - (x1 - x0)) * (band.y1 - band.y0));
        if (extra <= BAND_EXTRA_PIXELS || *count == BANDS_MAX) {
            *last = (band_t) { last->y0, band.y1, x0, x1 };
            return;
        }
    }
    bands[(*count)++] = band;
}

int damage_uncovered (area_t area, const area_t *covers, int count, area_t *out) {
    band_t bands[BANDS_MAX];
    int band_count = 0;
    for (int y = area.y0; y < area.y1;) {
        // Up to the next edge the same areas cover it.
        band_t band = { y, area.y1, area.x0, area.x0 };
        for (int i = 0; i < count; i++) {
            const area_t *cover = &covers[i];
            if (cover->y0 > y) {
                band.y1 = cover->y0 < band.y1 ? cover->y0 : band.y1;
            } else if (cover->y1 > y) {
                band.y1 = cover->y1 < band.y1 ? cover->y1 : band.y1;
                int x0 = cover->x0 > area.x0 ? cover->x0 : area.x0, x1 = cover->x1 < area.x1 ? cover->x1 : area.x1;
                if (x1 - x0 > band.x1 - band.x0) {
                    band.x0 = x0;
                    band.x1 = x1;
                }
            }
        }
        add_band(bands, &band_count, band);
        y = band.y1;
    }

    int found = 0;
    for (int i = 0; i < band_count; i++) {
        const band_t *band = &bands[i];
        if (band->x0 >= band->x1) {
            out[found++] = (area_t) { area.x0, band->y0, area.x1, band->y1 };
            continue;
        }
        if (band->x0 > area.x0) {
            out[found++] = (area_t) { area.x0, band->y0, band->x0, band->y1 };
        }
        if (band->x1 < area.x1) {
            out[found++] = (area_t) { band->x1, band->y0, area.x1, band->y1 };
        }
    }
    return found;
}
