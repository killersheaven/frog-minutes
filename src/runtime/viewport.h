#ifndef FROG_VIEWPORT_H
#define FROG_VIEWPORT_H

#include <stdint.h>

typedef struct FrogViewport {
    int x, y, w, h;
} FrogViewport;

/* One aspect-fit rectangle for both presentation and hit testing. */
static inline FrogViewport frog_fit_viewport(int w, int h, int game_w, int game_h)
{
    if (w <= 0 || h <= 0 || game_w <= 0 || game_h <= 0) return (FrogViewport){0};
    int fit_w = w, fit_h = h;
    if ((int64_t)w * game_h > (int64_t)h * game_w)
        fit_w = (int)((int64_t)h * game_w / game_h);
    else
        fit_h = (int)((int64_t)w * game_h / game_w);
    return (FrogViewport){(w - fit_w) / 2, (h - fit_h) / 2, fit_w, fit_h};
}

static inline int frog_map_pointer(FrogViewport v, int w, int h, int pixel_w, int pixel_h,
                                   int game_w, int game_h, float *x, float *y)
{
    if (w <= 0 || h <= 0 || v.w <= 0 || v.h <= 0) return 0;
    const float px = *x * pixel_w / w - v.x;
    const float py = *y * pixel_h / h - v.y;
    if (!(px >= 0 && py >= 0 && px < v.w && py < v.h)) return 0;
    *x = px * game_w / v.w;
    *y = py * game_h / v.h;
    return 1;
}
#endif
