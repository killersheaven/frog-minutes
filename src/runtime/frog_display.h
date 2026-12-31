#ifndef FROG_DISPLAY_H
#define FROG_DISPLAY_H
#include "viewport.h"
static inline FrogViewport frog_display_viewport(int w,int h,int game_w,int game_h,int fill)
{
    if (w<=0 || h<=0 || game_w<=0 || game_h<=0) return (FrogViewport){0};
    if (fill) return (FrogViewport){0,0,w,h};
    return frog_fit_viewport(w,h,game_w,game_h);
}
#endif

