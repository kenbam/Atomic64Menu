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

static void test_overlapping (void) {
    // A cross of two large areas is less work as one, a small one far away stays.
    drawn_t after[3] = { { 1, { 0, 100, 600, 400 } }, { 1, { 100, 0, 600, 400 } }, { 1, { 0, 460, 20, 470 } } };
    damage_t damage = { 0 };
    damage_find(&damage, NULL, 0, after, 3);
    assert(damage.count == 2);
    // The corners of a large area
    drawn_t corners[2] = { { 1, { 0, 0, 200, 200 } }, { 1, { 190, 190, 400, 400 } } };
    damage = (damage_t) { 0 };
    damage_find(&damage, NULL, 0, corners, 2);
    assert(damage.count == 2);
}

static area_t random_area (void) {
    return random_drawn().area;
}

static void test_random_covers (void) {
    for (int step = 0; step < 100000; step++) {
        area_t area = random_area(), covers[10], out[UNCOVERED_MAX];
        int count = rand() % 11;
        for (int i = 0; i < count; i++) {
            covers[i] = random_area();
        }
        uint8_t seen[HEIGHT][WIDTH] = { 0 };
        int found = damage_uncovered(area, covers, count, out);
        assert(found <= UNCOVERED_MAX);
        for (int i = 0; i < found; i++) {
            assert(out[i].x0 < out[i].x1 && out[i].y0 < out[i].y1);
            for (int y = out[i].y0; y < out[i].y1; y++) {
                for (int x = out[i].x0; x < out[i].x1; x++) {
                    assert(seen[y][x]++ == 0);
                    assert(x >= area.x0 && x < area.x1 && y >= area.y0 && y < area.y1);
                }
            }
        }
        for (int i = 0; i < count; i++) {
            for (int y = covers[i].y0; y < covers[i].y1; y++) {
                memset(&seen[y][covers[i].x0], 1, covers[i].x1 - covers[i].x0);
            }
        }
        for (int y = area.y0; y < area.y1; y++) {
            for (int x = area.x0; x < area.x1; x++) {
                assert(seen[y][x]);
            }
        }
    }
}

/** As large as the screen, and with so many covers that the limit is reached. */
static void test_many_covers (void) {
    static uint8_t seen[480][640];
    int full = 0;
    for (int step = 0; step < 2000; step++) {
        area_t area = { rand() % 100, rand() % 100, 540 + (rand() % 100), 380 + (rand() % 100) }, covers[24], out[UNCOVERED_MAX];
        int count = rand() % 25;
        for (int i = 0; i < count; i++) {
            int x = rand() % 600, y = rand() % 440;
            covers[i] = (area_t) { x, y, x + 1 + (rand() % (640 - x)) / (1 + (rand() % 6)), y + 1 + (rand() % (480 - y)) / (1 + (rand() % 6)) };
        }
        memset(seen, 0, sizeof(seen));
        int found = damage_uncovered(area, covers, count, out);
        assert(found <= UNCOVERED_MAX);
        full += found >= UNCOVERED_MAX - 3;
        for (int i = 0; i < found; i++) {
            assert(out[i].x0 >= area.x0 && out[i].x1 <= area.x1 && out[i].y0 >= area.y0 && out[i].y1 <= area.y1);
            for (int y = out[i].y0; y < out[i].y1; y++) {
                for (int x = out[i].x0; x < out[i].x1; x++) {
                    assert(seen[y][x]++ == 0);
                }
            }
        }
        for (int i = 0; i < count; i++) {
            for (int y = covers[i].y0; y < covers[i].y1; y++) {
                memset(&seen[y][covers[i].x0], 1, covers[i].x1 - covers[i].x0);
            }
        }
        for (int y = area.y0; y < area.y1; y++) {
            for (int x = area.x0; x < area.x1; x++) {
                assert(seen[y][x]);
            }
        }
    }
    assert(full > 50);
}

static void test_list_covers (void) {
    // A list with its selected row in the middle: a strip at each side, and the place of the selected row
    area_t covers[14], out[UNCOVERED_MAX];
    for (int i = 0; i < 14; i++) {
        int y = i < 6 ? i * 24 : (i * 24) + 40;
        covers[i] = (area_t) { 30 + (i % 3), y, 404 + (i % 3), y + 24 };
    }
    int found = damage_uncovered((area_t) { 20, 0, 430, 376 }, covers, 14, out);
    int pixels = 0;
    for (int i = 0; i < found; i++) {
        pixels += size(&out[i]);
    }
    assert(found <= 12 && pixels < (40 * 410) + (336 * 40));
}

int main (void) {
    test_random_covers();
    test_many_covers();
    test_list_covers();
    test_no_change();
    test_areas();
    test_overlapping();
    test_random_changes();
    return 0;
}
