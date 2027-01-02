#ifndef KH_DESKTOP_PAD_H
#define KH_DESKTOP_PAD_H
/* Host-only controller and keyboard cursor; direct guest touch coordinates, no mouse gain. */
#ifndef __ANDROID__
int kh_pad_visible=0, kh_pad_touching=0;
float kh_pad_x=.5f, kh_pad_y=.5f;
static SDL_Gamepad *kh_pad;
static int kh_armed=0, kh_rt=0, kh_mouse_down=0, kh_key_tap=0;
static Uint64 kh_tick=0;
static float kh_touch_x,kh_touch_y;
static void kh_pad_touch(CPU*c,const char*action,float x,float y){
    uint32_t a[3]={fbits(x),fbits(y),0};call_entry(c,action,3,a);
}
static void kh_pad_release(CPU*c){
    if(kh_pad_touching)kh_pad_touch(c,"MainActivity_NDKtouchesEnded",kh_touch_x,kh_touch_y);
    kh_pad_touching=0;
}
static void kh_pad_suspend(CPU*c){
    kh_pad_release(c);kh_pad_visible=0;kh_armed=0;kh_rt=0;kh_tick=0;kh_key_tap=0;
}
static void kh_pad_close(CPU*c){
    kh_pad_suspend(c);
    if(kh_pad){SDL_CloseGamepad(kh_pad);kh_pad=NULL;}
}
static float kh_unit(float v){return v<0?0:v>1?1:v;}
static int kh_pad_step(CPU*c,SDL_Window*w){
    if(kh_pad&&!SDL_GamepadConnected(kh_pad))kh_pad_close(c);
    if(!kh_pad){int n=0;SDL_JoystickID*ids=SDL_GetGamepads(&n);
        for(int i=0;i<n&&!kh_pad;i++)kh_pad=SDL_OpenGamepad(ids[i]);SDL_free(ids);}
    if(!(SDL_GetWindowFlags(w)&SDL_WINDOW_INPUT_FOCUS)||kh_mouse_down){kh_pad_suspend(c);return 0;}
    float x=0,y=0,rt=0;int a=0,start=0,back=0,l1=0;
    if(kh_pad){
        x=SDL_GetGamepadAxis(kh_pad,SDL_GAMEPAD_AXIS_LEFTX)/32768.0f;
        y=SDL_GetGamepadAxis(kh_pad,SDL_GAMEPAD_AXIS_LEFTY)/32768.0f;
        rt=SDL_GetGamepadAxis(kh_pad,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)/32767.0f;
        a=SDL_GetGamepadButton(kh_pad,SDL_GAMEPAD_BUTTON_SOUTH);
        start=SDL_GetGamepadButton(kh_pad,SDL_GAMEPAD_BUTTON_START);
        back=SDL_GetGamepadButton(kh_pad,SDL_GAMEPAD_BUTTON_BACK);
        l1=SDL_GetGamepadButton(kh_pad,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    }
    /* WASD and arrows share directions. Space taps; Left Shift drags.
     * kh_key_tap keeps a Space press shorter than one frame. */
    const bool *k=SDL_GetKeyboardState(NULL);
    int right=k[SDL_SCANCODE_D]||k[SDL_SCANCODE_RIGHT];
    int left=k[SDL_SCANCODE_A]||k[SDL_SCANCODE_LEFT];
    int down=k[SDL_SCANCODE_S]||k[SDL_SCANCODE_DOWN];
    int up=k[SDL_SCANCODE_W]||k[SDL_SCANCODE_UP];
    int kx=right-left, ky=down-up;
    int drag=k[SDL_SCANCODE_LSHIFT]?1:0;
    int held=right||left||down||up;
    if(k[SDL_SCANCODE_SPACE]||kh_key_tap)a=1;
    kh_key_tap=0;
    if(kx||ky){float n=kx&&ky?.70710678f:1.0f;x=kx*n;y=ky*n;}
    float mag=SDL_sqrtf(x*x+y*y);
    if(!kh_armed){if(!a&&!drag&&!held&&rt<.35f&&mag<=.18f&&!start&&!back&&!l1)kh_armed=1;else return 0;}
    if(start&&back&&l1){kh_pad_suspend(c);LOG("controller: save and return");return 1;}
    kh_rt=rt >= (kh_rt?.35f:.55f);
    int pw=0,ph=0;if(!SDL_GetWindowSizeInPixels(w,&pw,&ph))return 0;
    FrogViewport v=frog_display_viewport(pw,ph,g_screen_w,g_screen_h,g_fill_screen);
    if(v.w<=2||v.h<=2){kh_pad_suspend(c);return 0;}
    Uint64 now=SDL_GetTicks();float dt=kh_tick?(float)(now-kh_tick)/1000.0f:.016f;
    kh_tick=now;if(dt>.040f)dt=.040f;
    float ox=kh_pad_x,oy=kh_pad_y;
    if(mag>.18f){float strength=((mag>1?1:mag)-.18f)/.82f;
        kh_pad_x=kh_unit(ox+x/mag*strength*1.15f*dt*v.h/v.w);
        kh_pad_y=kh_unit(oy+y/mag*strength*1.15f*dt);
        kh_pad_visible=1;}
    float gx=(1+kh_pad_x*(v.w-3))*g_screen_w/v.w;
    float gy=(1+kh_pad_y*(v.h-3))*g_screen_h/v.h;
    if(a||kh_rt||drag){
        kh_pad_visible=1;
        if(!kh_pad_touching){kh_pad_touch(c,"MainActivity_NDKtouchesBegan",gx,gy);kh_pad_touching=1;}
        else if(gx!=kh_touch_x||gy!=kh_touch_y)kh_pad_touch(c,"MainActivity_NDKtouchesMoved",gx,gy);
        kh_touch_x=gx;kh_touch_y=gy;
    }else kh_pad_release(c);
    return 0;
}
#endif
#endif
