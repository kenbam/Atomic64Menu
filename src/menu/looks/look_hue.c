/**
 * @file look_hue.c
 * @brief Colors as lightness, chroma and hue
 * @ingroup menu
 *
 * The numbers are from Björn Ottosson, "A perceptual color space for image processing" (public domain).
 */

#include <math.h>

#include "look_hue.h"

#define GRAY    (0.04f)         // Up to this chroma

static float to_linear (uint8_t value) {
    float v = value / 255.0f;
    return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
}

static uint8_t from_linear (float v) {
    v = fmaxf(0.0f, fminf(1.0f, v));
    return lroundf((v <= 0.0031308f ? v * 12.92f : (1.055f * powf(v, 1.0f / 2.4f)) - 0.055f) * 255.0f);
}

look_hue_t look_hue_from (color_t color) {
    float r = to_linear(color.r), g = to_linear(color.g), b = to_linear(color.b);
    float l = cbrtf((0.4122214708f * r) + (0.5363325363f * g) + (0.0514459929f * b));
    float m = cbrtf((0.2119034982f * r) + (0.6806995451f * g) + (0.1073969566f * b));
    float s = cbrtf((0.0883024619f * r) + (0.2817188376f * g) + (0.6299787005f * b));
    float x = (1.9779984951f * l) - (2.4285922050f * m) + (0.4505937099f * s);
    float y = (0.0259040371f * l) + (0.7827717662f * m) - (0.8086757660f * s);
    return (look_hue_t) {
        .lightness = (0.2104542553f * l) + (0.7936177850f * m) - (0.0040720468f * s),
        .chroma = sqrtf((x * x) + (y * y)),
        .hue = atan2f(y, x),
    };
}

color_t look_hue_to_color (look_hue_t it) {
    float x = it.chroma * cosf(it.hue), y = it.chroma * sinf(it.hue);
    float l = it.lightness + (0.3963377774f * x) + (0.2158037573f * y);
    float m = it.lightness - (0.1055613458f * x) - (0.0638541728f * y);
    float s = it.lightness - (0.0894841775f * x) - (1.2914855480f * y);
    l = l * l * l;
    m = m * m * m;
    s = s * s * s;
    return RGBA32(
        from_linear((4.0767416621f * l) - (3.3077115913f * m) + (0.2309699292f * s)),
        from_linear((-1.2684380046f * l) + (2.6097574011f * m) - (0.3413193965f * s)),
        from_linear((-0.0041960863f * l) - (0.7034186147f * m) + (1.7076147010f * s)), 255);
}

look_hue_t look_hue_near (look_hue_t to, look_hue_t from) {
    if (to.chroma < GRAY) {
        to.hue = from.hue;
    }
    to.hue = from.hue + remainderf(to.hue - from.hue, 2.0f * (float)M_PI);
    return to;
}
