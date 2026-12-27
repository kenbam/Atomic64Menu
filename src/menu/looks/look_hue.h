/**
 * @file look_hue.h
 * @brief Colors as lightness, chroma and hue (OKLCH), to go from one to another without a muddy one in between
 * @ingroup menu
 */

#ifndef LOOK_HUE_H__
#define LOOK_HUE_H__

#include <rdpq.h>

typedef struct {
    float lightness, chroma;
    float hue;                  /**< Radians */
} look_hue_t;

#define LOOK_HUE_GRAY   (0.005f)        // Up to this chroma the hue means nothing.

look_hue_t look_hue_from (color_t color);
color_t look_hue_to_color (look_hue_t it);

/** @brief The same color as `to`, with a hue on the short way from `from`. A gray takes the hue of the other one. */
look_hue_t look_hue_near (look_hue_t to, look_hue_t from);

#endif /* LOOK_HUE_H__ */
