#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "surface.h"

typedef struct {
    uint8_t r, g, b, a;
} color_t;
#define RGBA32(r, g, b, a) ((color_t) { (r), (g), (b), (a) })
#define color_from_packed16(c) RGBA32((c) >> 8, (c) >> 3, (c) << 2, 0xFF)

#include "cartridge_model.c"

static int images = 0;

pose_t scene3d_pose (float yaw, float pitch, float roll, vec3_t position, float scale) { return (pose_t) { 0 }; }
static material_t used;
void scene3d_set_material (const material_t *material) { used = *material; }
float scene3d_get_light (vec3_t normal, const material_t *material) { return material->ambient + (0.7f * material->diffuse); }
float scene3d_get_facing (const pose_t *pose, vec3_t point, vec3_t normal) { return 1.0f; }
bool scene3d_is_mirrored (void) { return false; }
void scene3d_begin_plain (void) {}
void scene3d_begin_images (void) {}
void scene3d_polygon (const pose_t *pose, const vec3_t *points, int count, vec3_t normal, color_t color) {}
void scene3d_rectangle (const pose_t *pose, float x0, float y0, float x1, float y1, float z, color_t color) {}
void scene3d_line (const pose_t *pose, vec3_t a, vec3_t b, float width, vec3_t normal, color_t color) {}
void scene3d_grid (const pose_t *pose, const surface_point_t *points, int columns, int rows, color_t color) {}
void scene3d_find_normals (surface_point_t *points, int columns, int rows) {}

/** The label has to be inside of the image, and as far from its middle in all sizes. */
void scene3d_image (const pose_t *pose, const vec3_t corners[3], vec3_t normal, const surface_t *image, int s0, int t0, int s1, int t1) {
    assert(s0 >= 0 && s0 < s1 && s1 <= image->width);
    assert(t0 >= 0 && t0 < t1 && t1 <= image->height);
    assert(abs(t0 + t1 - image->height - (35 + 126 - 158)) <= image->height % 2);
    images++;
}

int main (void) {
    static const struct { int width, height; bool is_scan; } sizes[] = {
        { 158, 158, true }, { 158, 112, true }, { 158, 107, true }, { 158, 106, false }, { 112, 158, false }, { 64, 48, false }, { 1, 1, false }, { 256, 240, false },
    };
    pose_t pose = { 0 };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        surface_t image = surface_alloc(FMT_RGBA16, sizes[i].width, sizes[i].height);
        assert(cartridge_model_is_scan(&image) == sizes[i].is_scan);
        if (sizes[i].is_scan) {
            cartridge_look_t look = { .shell = cartridge_model_find_shell(&image), .scan = &image };
            cartridge_model_draw(&pose, &look);
        }
        surface_free(&image);
    }
    assert(images == 3);

    // When it is read, the front is as bright as the scan
    cartridge_model_draw(&pose, &(cartridge_look_t) { .reading_light = 1.0f });
    assert(fabsf(scene3d_get_light(front, &used) - scan_light) < 0.001f && used.shine == 0.0f);
    cartridge_model_draw(&pose, &(cartridge_look_t) { 0 });
    assert(used.ambient == plastic.ambient && used.shine == plastic.shine);

    surface_t scan = surface_alloc(FMT_RGBA16, 158, 107);
    cartridge_model_draw(&pose, &(cartridge_look_t) { .scan = &scan, .is_label_covered = true });
    assert(images == 3);
    surface_free(&scan);
    assert(cartridge_model_get_shell("NZSE").r == 0xB0);
    assert(cartridge_model_get_shell("NZSP").r == 0x92);
    return 0;
}
