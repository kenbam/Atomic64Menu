#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "damage.c"

#define WIDTH   (64)
#define HEIGHT  (48)
#define MAX     (12)

typedef uint32_t picture_t[HEIGHT][WIDTH];

/** Half of the things that are drawn are transparent, so what is below shows too. */
static void draw (picture_t picture, const drawn_t *list, int count, const area_t *part) {
    for (int y = part->y0; y < part->y1; y++) {
        for (int x = part->x0; x < part->x1; x++) {
            picture[y][x] = 0;
        }
    }
    for (int i = 0; i < count; i++) {
        area_t area = list[i].area;
        if (!area_intersect(&area, part)) {
            continue;
        }
        for (int y = area.y0; y < area.y1; y++) {
            for (int x = area.x0; x < area.x1; x++) {
                picture[y][x] = list[i].hash % 2 ? list[i].hash : (picture[y][x] * 31) + list[i].hash;
            }
        }
    }
}

static drawn_t random_drawn (void) {
    int x = rand() % (WIDTH - 1), y = rand() % (HEIGHT - 1);
    return (drawn_t) { rand() % 5, { x, y, x + 1 + (rand() % (WIDTH - x)), y + 1 + (rand() % (HEIGHT - y)) } };
}

static void test_random_changes (void) {
    static const area_t all = { 0, 0, WIDTH, HEIGHT };
    drawn_t before[MAX] = { 0 }, after[MAX];
    static picture_t shown, expected;
    int before_count = 0;
    draw(shown, before, 0, &all);
    for (int round = 0; round < 200000; round++) {
        int after_count = 0;
        for (int i = 0; i < before_count; i++) {
            if (rand() % 6 && after_count < MAX) {
                after[after_count++] = before[i];
            }
            if (rand() % 8 == 0 && after_count < MAX) {
                after[after_count++] = random_drawn();
            }
        }
        if (after_count < MAX) {
            after[after_count++] = random_drawn();
        }
        if (rand() % 5 == 0 && after_count > 1) {
            int i = rand() % (after_count - 1);
            drawn_t swapped = after[i];
            after[i] = after[i + 1];
            after[i + 1] = swapped;
        }
        damage_t damage = { 0 };
        damage_find(&damage, before, before_count, after, after_count);
        assert(damage.count <= DAMAGE_AREAS_MAX);
        for (int i = 0; i < damage.count; i++) {
            draw(shown, after, after_count, &damage.areas[i]);
        }
        draw(expected, after, after_count, &all);
        assert(memcmp(shown, expected, sizeof(shown)) == 0);
        memcpy(before, after, sizeof(after));
        before_count = after_count;
    }
}

static void test_no_change (void) {
    drawn_t list[2] = { random_drawn(), random_drawn() };
    damage_t damage = { 0 };
    damage_find(&damage, list, 2, list, 2);
    assert(damage.count == 0);
}

static void test_areas (void) {
    // Rows below each other become one area, far away ones don't.
    damage_t damage = { 0 };
    damage_add(&damage, (area_t) { 0, 0, 400, 20 });
    damage_add(&damage, (area_t) { 0, 40, 400, 60 });
    assert(damage.count == 2);
    damage_add(&damage, (area_t) { 0, 20, 400, 40 });
    assert(damage.count == 1 && damage.areas[0].y0 == 0 && damage.areas[0].y1 == 60);
    damage_add(&damage, (area_t) { 0, 400, 400, 420 });
    assert(damage.count == 2);
}

int main (void) {
    test_no_change();
    test_areas();
    test_random_changes();
    return 0;
}
