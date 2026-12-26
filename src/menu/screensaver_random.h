#ifndef MENU_SCREENSAVER_RANDOM_H__
#define MENU_SCREENSAVER_RANDOM_H__

#include <stdlib.h>

/** @brief A whole number from 0 up to, but not including, limit. screensaver.c seeds rand(). */
static inline int random_int(int limit) {
    return (int)(((long long)rand() * limit) / ((long long)RAND_MAX + 1));
}

static inline float random_float(float min, float max) {
    return min + ((max - min) * ((float)rand() / (float)RAND_MAX));
}

#endif
