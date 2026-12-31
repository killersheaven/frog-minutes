#ifndef FROG_QOL_H
#define FROG_QOL_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
/* Host-only, opt-in resampling of verified standalone sprite files. No modified assets saved. */
typedef struct { const char *path; int n; } FrogSpriteRule;
static const FrogSpriteRule frog_sprite_rules[] = {
    {"Game/Texture/FROG/akame_walk_01.png", 64},
    {"Game/Texture/FROG/akame_walk_02.png", 64},
    {"Game/Texture/FROG/akame_walk_03.png", 64},
    {"Game/Texture/FROG/akame_walk_04.png", 64},
    {"Game/Texture/FROG/akame_walk_05.png", 64},
    {"Game/Texture/FROG/akame_walk_06.png", 64},
    {"Game/Texture/FROG/akame_walk_07.png", 64},
    {"Game/Texture/FROG/akame_walk_08.png", 64},
    {"Game/Texture/FROG/ama_eat01.png", 128},
    {"Game/Texture/FROG/ama_eat02.png", 128},
    {"Game/Texture/FROG/ama_eat03.png", 64},
    {"Game/Texture/FROG/ama_idle01.png", 64},
    {"Game/Texture/FROG/ama_idle02.png", 64},
    {"Game/Texture/FROG/ama_idle03.png", 64},
    {"Game/Texture/FEED/batterflyfry1.png", 128},
    {"Game/Texture/FEED/batterflyfry2.png", 128},
    {"Game/Texture/FROG/bel_idle_01.png", 128},
    {"Game/Texture/FROG/bel_idle_02.png", 128},
    {"Game/Texture/FROG/bel_jump_01.png", 128},
    {"Game/Texture/FROG/cob_idle_01.png", 64},
    {"Game/Texture/FROG/cob_idle_02.png", 64},
    {"Game/Texture/FROG/cob_idle_03.png", 64},
    {"Game/Texture/FROG/cob_jump_01.png", 128},
    {"Game/Texture/FEED/fly_fry_01.png", 32},
    {"Game/Texture/FEED/fly_fry_02.png", 32},
    {"Game/Texture/FROG/fut_walk_01.png", 64},
    {"Game/Texture/FROG/fut_walk_02.png", 64},
    {"Game/Texture/FROG/fut_walk_03.png", 64},
    {"Game/Texture/FROG/fut_walk_04.png", 64},
    {"Game/Texture/FROG/fut_walk_05.png", 64},
    {"Game/Texture/FROG/fut_walk_06.png", 64},
    {"Game/Texture/FROG/fut_walk_07.png", 64},
    {"Game/Texture/FROG/fut_walk_08.png", 64},
    {"Game/Texture/FEED/gra_idle_01.png", 32},
    {"Game/Texture/FEED/gra_idle_02.png", 32},
    {"Game/Texture/FEED/gra_idle_03.png", 32},
    {"Game/Texture/FEED/grasshopper_01.png", 32},
    {"Game/Texture/FROG/hik_idle.png", 128},
    {"Game/Texture/FEED/kat_walk_01.png", 64},
    {"Game/Texture/FEED/kat_walk_02.png", 64},
    {"Game/Texture/FROG/kin_idle_01.png", 64},
    {"Game/Texture/FROG/kin_idle_02.png", 64},
    {"Game/Texture/FROG/kin_idle_03.png", 64},
    {"Game/Texture/FROG/kin_jump_01.png", 128},
    {"Game/Texture/FROG/shi_walk_01.png", 64},
    {"Game/Texture/FROG/shi_walk_02.png", 64},
    {"Game/Texture/FROG/shi_walk_03.png", 64},
    {"Game/Texture/FROG/shi_walk_04.png", 64},
    {"Game/Texture/FROG/shi_walk_05.png", 64},
    {"Game/Texture/FROG/shi_walk_06.png", 64},
    {"Game/Texture/FROG/shi_walk_07.png", 64},
    {"Game/Texture/FROG/shi_walk_08.png", 64},
    {"Game/Texture/FEED/tom_fry.png", 64},
    {"Game/Texture/FROG/uru_walk_01.png", 64},
    {"Game/Texture/FROG/uru_walk_02.png", 64},
    {"Game/Texture/FROG/uru_walk_03.png", 64},
    {"Game/Texture/FROG/uru_walk_04.png", 64},
    {"Game/Texture/FROG/uru_walk_05.png", 64},
    {"Game/Texture/FROG/uru_walk_06.png", 64},
    {"Game/Texture/FROG/uru_walk_07.png", 64},
    {"Game/Texture/FROG/uru_walk_08.png", 64},
};
static inline int frog_sprite_eligible(const char *p,int w,int h,int alpha_only){
    if(!p||alpha_only||w!=h||w<32||w>128)return 0;
    if(!strncmp(p,"assets/",7))p+=7;
    for(size_t i=0;i<sizeof frog_sprite_rules/sizeof frog_sprite_rules[0];++i)
        if(w==frog_sprite_rules[i].n&&!strcmp(p,frog_sprite_rules[i].path))return 1;
    return 0;
}
static inline int frog_clampi(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static inline float frog_clampf(float v,float lo,float hi){return v<lo?lo:v>hi?hi:v;}
static inline float frog_cubic(float p0,float p1,float p2,float p3,float t){
    return p1+0.5f*t*(p2-p0+t*(2*p0-5*p1+4*p2-p3+t*(3*(p1-p2)+p3-p0)));
}
/* Catmull-Rom with local extrema clamp: no overshoot, no new alpha halos,
   premultiplied RGB never exceeds alpha; clamp borders instead of sampling across them. */
static inline uint8_t *frog_sprite_2x(const uint8_t *src,int w,int h){
    if(!src||w<=0||h<=0||w>128||h>128)return NULL;
    const int dw=w*2,dh=h*2;uint8_t *out=(uint8_t*)malloc((size_t)dw*dh*4);if(!out)return NULL;
    for(int y=0;y<dh;y++)for(int x=0;x<dw;x++){
        float sx=(x+0.5f)*0.5f-0.5f,sy=(y+0.5f)*0.5f-0.5f;
        int ix=(int)floorf(sx),iy=(int)floorf(sy);float fx=sx-ix,fy=sy-iy;uint8_t *d=out+((size_t)y*dw+x)*4;
        for(int c=0;c<4;c++){
            float v[4];int mn=255,mx=0;
            for(int j=-1;j<=2;j++){
                float q[4];for(int i=-1;i<=2;i++){
                    int xx=frog_clampi(ix+i,0,w-1),yy=frog_clampi(iy+j,0,h-1);int z=src[((size_t)yy*w+xx)*4+c];q[i+1]=(float)z;
                    if(i>=0&&i<=1&&j>=0&&j<=1){if(z<mn)mn=z;if(z>mx)mx=z;}
                }v[j+1]=frog_cubic(q[0],q[1],q[2],q[3],fx);
            }float a=frog_clampf(frog_cubic(v[0],v[1],v[2],v[3],fy),(float)mn,(float)mx);d[c]=(uint8_t)(a+0.5f);
        }for(int c=0;c<3;c++)if(d[c]>d[3])d[c]=d[3];
    }return out;
}
/* Absolute tap location is never scaled. Only held motion changes speed. */
static inline void frog_drag_move(float x,float y,float *raw_x,float *raw_y,float *guest_x,float *guest_y,int gain,int w,int h){
    if(gain==100){*guest_x=x;*guest_y=y;}else{
        *guest_x=frog_clampf(*guest_x+(x-*raw_x)*gain/100.0f,0.0f,(float)(w-1));
        *guest_y=frog_clampf(*guest_y+(y-*raw_y)*gain/100.0f,0.0f,(float)(h-1));
    }*raw_x=x;*raw_y=y;
}
#endif
