/**
 * @file damage.c
 * @brief Finding the parts of a picture that changed
 * @ingroup menu
 */

#include <stddef.h>
#include <string.h>

#include "damage.h"

#define EXTRA_PIXELS    (2000)      // What setting up another area costs, about
#define HIDDEN_PIXELS_MIN   (300)   // Drawing less for nothing is faster than drawing more areas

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
}

/** Cuts an area into what is above, below, left and right of the cover. */
static int cut (const area_t *area, const area_t *cover, area_t out[4]) {
    const area_t pieces[4] = {
        // The outer ones get the whole height, because rows and boxes mostly have the next one below.
        { area->x0, area->y0, cover->x0, area->y1 }, { cover->x1, area->y0, area->x1, area->y1 },
        { cover->x0, area->y0, cover->x1, cover->y0 }, { cover->x0, cover->y1, cover->x1, area->y1 },
    };
    int count = 0;
    for (int i = 0; i < 4; i++) {
        if (pieces[i].x0 < pieces[i].x1 && pieces[i].y0 < pieces[i].y1) {
            out[count++] = pieces[i];
        }
    }
    return count;
}

int damage_uncovered (area_t area, const area_t *covers, int count, area_t *out) {
    int found = 1;
    out[0] = area;
    for (int i = 0; i < count; i++) {
        for (int j = found - 1; j >= 0; j--) {
            area_t cover = covers[i], pieces[4];
            if (!area_intersect(&cover, &out[j]) || size(&cover) < HIDDEN_PIXELS_MIN) {
                continue;
            }
            int piece_count = cut(&out[j], &cover, pieces);
            if (found - 1 + piece_count > UNCOVERED_MAX) {
                continue;
            }
            // Only from here on, so the ones that are still to be looked at keep their places.
            out[j] = out[--found];
            for (int k = 0; k < piece_count; k++) {
                out[found++] = pieces[k];
            }
        }
    }
    return found;
}
