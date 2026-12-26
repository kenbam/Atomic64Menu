/**
 * @file damage.h
 * @brief Finding the parts of a picture that changed
 * @ingroup menu
 */

#ifndef DAMAGE_H__
#define DAMAGE_H__

#include <stdbool.h>
#include <stdint.h>

#define DAMAGE_AREAS_MAX    (8)

/** @brief Pixels from x0 and y0 up to but without x1 and y1. */
typedef struct {
    int16_t x0, y0, x1, y1;
} area_t;

/** @brief Something that was drawn. Equal hashes mean equal pixels. */
typedef struct {
    uint32_t hash;
    area_t area;
} drawn_t;

typedef struct {
    bool is_joined;             /**< Rather a few large areas that are next to each other, because there is a lot to draw in each of them */
    int count;
    area_t areas[DAMAGE_AREAS_MAX];
} damage_t;

/** @brief The part that both have. Returns false if there is none. */
bool area_intersect (area_t *area, const area_t *other);

/** @brief The smallest area with both in it. */
area_t area_join (const area_t *a, const area_t *b);

/** @brief Add an area, joined with others where that costs few extra pixels. */
void damage_add (damage_t *damage, area_t area);

/** @brief Every pixel that can differ between two pictures drawn in this order is in one of the areas. */
void damage_find (damage_t *damage, const drawn_t *before, int before_count, const drawn_t *after, int after_count);

/**
 * @brief Find what still shows of an area when other areas are drawn over it.
 *
 * @param out Gets up to DAMAGE_AREAS_MAX areas, which don't overlap. They can have some covered pixels too.
 * @return How many there are.
 */
int damage_uncovered (area_t area, const area_t *covers, int count, area_t *out);

#endif /* DAMAGE_H__ */
