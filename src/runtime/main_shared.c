/* froggrav host: an SDL3 window standing in for the Android activity and
 * GLSurfaceView, driving the game's JNI entry points the way the Java side
 * did: setAssetManager, onCreate, onStart, onResume, then on the GL thread
 * onSurfaceCreated, onSurfaceChanged and onDrawFrame every frame. Mouse and
 * touch input become NDKtouches* calls. */
#include "runtime.h"
#ifdef __ANDROID__
#include <SDL3/SDL_main.h>
#include <android/log.h>
#include "android_egl_workers.h"
#endif
#include "frog_display.h"
#include "qol.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "funcs.h"

int g_screen_w = 1280, g_screen_h = 720;
int g_fill_screen = 0;
int g_sprite_2x = 0;
const char *g_lang = "en";
extern int g_quit_requested;

static FILE *logfile;

void logf_(const char *fmt, ...)
{
    char b[4096];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    fprintf(stdout, "%s\n", b);
#ifdef __ANDROID__
    __android_log_write(ANDROID_LOG_INFO,"KH_FROG",b);
#endif
    if (logfile) { fprintf(logfile, "%s\n", b); fflush(logfile); }
}

_Noreturn void fatal(const char *fmt, ...)
{
    char b[4096];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    fprintf(stderr, "[froggrav] fatal: %s\n", b);
#ifdef __ANDROID__
    __android_log_write(ANDROID_LOG_ERROR,"KH_FROG",b);
#endif
    if (logfile) { fprintf(logfile, "fatal: %s\n", b); fflush(logfile); }
#ifdef __ANDROID__
    /* Preserve the triggering error before the isolated game process retires. */
    extern char g_save_dir[1024];
    if (g_save_dir[0]) {
        char path[1100]; int n=snprintf(path,sizeof path,"%slast-error.txt",g_save_dir);
        if(n>0 && n<(int)sizeof path) { FILE *receipt=fopen(path,"wb"); if(receipt){ fputs(b,receipt); fputc('\n',receipt); fflush(receipt); fclose(receipt); } }
    }
#endif
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Frog Minutes", b, NULL);
#ifdef __ANDROID__
    /* This is a fatal failure, not a successful game exit. Do not run native
       global teardown while detached guest/Binder threads may still be active. */
    fflush(stderr); _Exit(EXIT_FAILURE);
#else
    exit(1);
#endif
}

/* JNI entry points, from the lifter's jni.inc */
typedef struct { const char *name; GuestFn fn; } JniEntry;
static const JniEntry jni_entries[] = {
#define JNI(name, fn) {name, fn},
#include "jni.inc"
#undef JNI
};

static GuestFn entry(const char *suffix)
{
    for (size_t i = 0; i < sizeof jni_entries / sizeof jni_entries[0]; i++) {
        const char *n = jni_entries[i].name;
        size_t ln = strlen(n), ls = strlen(suffix);
        if (ln >= ls && !strcmp(n + ln - ls, suffix)) return jni_entries[i].fn;
    }
    fatal("no JNI entry point ending in %s", suffix);
}

static void call_entry(CPU *c, const char *suffix, int n, const uint32_t *args)
{
    uint32_t a[8] = {jni_env(), jni_new_object("jp/co/artnw/kaerugoogleplay/MainActivity")};
    for (int i = 0; i < n; i++) a[2 + i] = args[i];
    GuestFn fn = entry(suffix);
    uint32_t saved[16];
    memcpy(saved, c->r, sizeof saved);
    int total = n + 2;
    uint32_t sp = c->r[13];
    if (total > 4) {
        sp = (sp - 4u * (uint32_t)(total - 4)) & ~7u;
        for (int i = 4; i < total; i++) st32(sp + 4u * (uint32_t)(i - 4), a[i]);
    }
    c->r[13] = sp;
    for (int i = 0; i < 4; i++) c->r[i] = a[i];
    c->r[14] = 0xFFFF0000u; /* return sentinel */
    fn(c);
    memcpy(c->r, saved, sizeof saved);
}

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static const char *find_apk(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (strstr(argv[i], ".apk")) return argv[i];
    static const char *names[] = {"jp.co.artnw.kaerugoogleplay-1.apk", "frogminutes.apk", "game.apk"};
    static char path[1024];
    const char *base = SDL_GetBasePath();
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s%s", base ? base : "", names[i]);
        FILE *f = fopen(path, "rb");
        if (f) { fclose(f); return path; }
    }
    return NULL;
}

#define LANG_JA 0 /* SceneBase::m_device_language, confirmed by test runs; */
#define LANG_EN 1 /* other values crash the resource thread */
static int map_window_pointer(SDL_Window *win, float *x, float *y)
{
    int w = 0, h = 0, pixel_w = 0, pixel_h = 0;
    if (!SDL_GetWindowSize(win, &w, &h) || !SDL_GetWindowSizeInPixels(win, &pixel_w, &pixel_h))
        return 0;
    FrogViewport v = frog_display_viewport(pixel_w, pixel_h, g_screen_w, g_screen_h, g_fill_screen);
    return frog_map_pointer(v, w, h, pixel_w, pixel_h, g_screen_w, g_screen_h, x, y);
}

#include "desktop_pad.h"

int main(int argc, char **argv)
{
    int muted = 0, background = 0, max_frames = 0, fullscreen = 0;
    int drag_gain=100, escape_return=0;
    int window_w = g_screen_w, window_h = g_screen_h, explicit_size = 0;
    struct Tap { int frame; float x, y, x2, y2; int len; } taps[128]; /* len 0: tap */
    int n_taps = 0;
    const char *shot_dir = NULL; int shot_every = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--ja")) g_lang = "ja";
        else if (!strcmp(argv[i], "--mute")) muted = 1;
        else if (!strcmp(argv[i], "--sprite-2x")) g_sprite_2x=1;
        else if (!strcmp(argv[i], "--escape-return")) escape_return=1;
#ifndef __ANDROID__
        else if (!strncmp(argv[i], "--drag-gain=",12)) { char *end=NULL; long v=strtol(argv[i]+12,&end,10); if(!end||*end||end==argv[i]+12||v<50||v>200) fatal("invalid drag sensitivity"); drag_gain=(int)v; }
#endif
        else if (!strcmp(argv[i], "--background")) background = 1; /* test runs: don't take focus */
        else if (!strcmp(argv[i], "--offscreen")) { extern int g_offscreen; g_offscreen = 1; background = 1; }
        else if (!strncmp(argv[i], "--frames=", 9)) max_frames = atoi(argv[i] + 9);
        else if (!strncmp(argv[i], "--shots=", 8)) { shot_every = atoi(argv[i] + 8); }
        else if (!strncmp(argv[i], "--tap=", 6) && n_taps < 128) {
            float x = 0, y = 0; int f = 0;
            if (sscanf(argv[i] + 6, "%d:%f,%f", &f, &x, &y) == 3) taps[n_taps++] = (struct Tap){f, x, y, x, y, 0};
        }
        else if (!strncmp(argv[i], "--drag=", 7) && n_taps < 128) {
            float x = 0, y = 0, x2 = 0, y2 = 0; int f = 0;
            if (sscanf(argv[i] + 7, "%d:%f,%f,%f,%f", &f, &x, &y, &x2, &y2) == 5) taps[n_taps++] = (struct Tap){f, x, y, x2, y2, 20};
        }
        else if (!strncmp(argv[i], "--shotdir=", 10)) shot_dir = argv[i] + 10;
        else if (!strncmp(argv[i], "--savedir=", 10)) {
            extern char g_save_dir[1024];
            snprintf(g_save_dir, sizeof g_save_dir, "%s/", argv[i] + 10);
            SDL_CreateDirectory(g_save_dir);
        }
        else if (!strcmp(argv[i], "--fullscreen")) fullscreen = 1;
        else if (!strcmp(argv[i], "--fill-screen")) g_fill_screen=1;
        else if (!strcmp(argv[i], "--aspect=4:3")) { g_screen_w=960; g_screen_h=720; }
        else if (!strcmp(argv[i], "--aspect=16:9")) { g_screen_w=1280; g_screen_h=720; }
        else if (!strncmp(argv[i], "--aspect=",9)) fatal("invalid game aspect");
        else if (!strncmp(argv[i], "--size=", 7)) {
            explicit_size=1;
            if (sscanf(argv[i] + 7, "%dx%d", &window_w, &window_h) != 2 ||
                window_w <= 0 || window_h <= 0) fatal("invalid window size");
        }
    }
    if (!explicit_size) { window_w=g_screen_w; window_h=g_screen_h; }
    if (background) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"1");
    /* Process WILL_ENTER_BACKGROUND before a task can be removed. */
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE,"0");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) fatal("SDL_Init: %s", SDL_GetError());
#ifndef __ANDROID__
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) LOG("controller unavailable: %s", SDL_GetError());
#endif
    {
        char lp[1024];
        extern const char *save_dir(void);
        snprintf(lp, sizeof lp, "%sfroggrav.log", save_dir());
        logfile = fopen(lp, "w");
    }

    const char *apk = find_apk(argc, argv);
    if (!apk || !apk_open(apk))
        fatal("Put your own copy of the Frog Minutes APK (jp.co.artnw.kaerugoogleplay-1.apk) next to froggrav.exe, "
              "or pass its path on the command line.");

    mem_reserve();
    heap_init();
    extern void libc_init(void);
    libc_init();
    size_t solen = 0;
    uint8_t *so = apk_read("lib/armeabi/libKaeruMain.so", &solen);
    if (!so) fatal("the APK has no lib/armeabi/libKaeruMain.so");
    image_load(so, solen);
    free(so);
    jni_init();

    extern int g_offscreen;
#ifdef __ANDROID__
    if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0))
        fatal("Android GLES3 selection failed: %s", SDL_GetError());
#endif
    SDL_WindowFlags window_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifndef _WIN32
    window_flags |= SDL_WINDOW_OPENGL;
#endif
    if (g_offscreen) window_flags |= SDL_WINDOW_HIDDEN;
    else if (fullscreen) window_flags |= SDL_WINDOW_FULLSCREEN;
    SDL_Window *win = SDL_CreateWindow("Frog Minutes", window_w, window_h, window_flags);
    if (!win) fatal("SDL_CreateWindow: %s", SDL_GetError());
    extern void gl_create(SDL_Window *win), gl_swap(void);
    gl_create(win);
    gl_init();
    extern void gl_guest_surface_init(int, int);
    gl_guest_surface_init(g_screen_w, g_screen_h);
    /* --mute keeps the mixer running at zero gain: the game polls its players
     * and releases them when they finish, so muted runs must play in time too */
    { extern void audio_init(int muted); audio_init(muted); }

    CPU *c = cpu_current();
    image_run_init(c);
    {
        uint32_t onload = image_symbol("JNI_OnLoad");
        uint32_t args[2] = {jni_vm(), 0};
        if (onload) LOG("JNI_OnLoad -> %08X", guest_call(c, onload, 2, args));
    }
    uint32_t am = 0x7B000001u;
    call_entry(c, "MainActivity_NDKsetAssetManager", 1, &am);
    /* Device language: SceneBase::m_device_language picks the _en/_jp UI art
     * and CSV text columns (the Java side set it from the system locale). */
    {
        uint32_t lang = image_symbol("_ZN9SceneBase17m_device_languageE") & ~1u;
        int v = !strcmp(g_lang, "ja") ? LANG_JA : LANG_EN;
        if (getenv("FROG_LANGVAL")) v = atoi(getenv("FROG_LANGVAL"));
        if (lang) st32(lang, (uint32_t)v);
    }
    call_entry(c, "MainActivity_NDKonCreate", 0, NULL);
    call_entry(c, "MainActivity_NDKonStart", 0, NULL);
    call_entry(c, "GLRenderer_NDKonSurfaceCreated", 0, NULL);
    uint32_t wh[2] = {(uint32_t)g_screen_w, (uint32_t)g_screen_h};
    call_entry(c, "GLRenderer_NDKonSurfaceChanged", 2, wh);
    call_entry(c, "GLRenderer_NDKonResume", 0, NULL);

    int down = 0, running = 1, frame = 0;
    float last_x = 0, last_y = 0, raw_x=0, raw_y=0;
    while (running && !g_quit_requested && (!max_frames || frame < max_frames)) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            /* scripted runs (--tap) ignore the real mouse, so a click into the
             * test window can't change what the script sees */
            if (n_taps && e.type != SDL_EVENT_QUIT) continue;
            switch (e.type) {
            case SDL_EVENT_QUIT: LOG("quit: window closed at frame %d", frame); running = 0; break;
#ifdef __ANDROID__
            case SDL_EVENT_WILL_ENTER_BACKGROUND: LOG("Android background: save and return to launcher"); running=0; break;
#endif
            case SDL_EVENT_KEY_DOWN:
#ifndef __ANDROID__
                if(!e.key.repeat&&e.key.scancode==SDL_SCANCODE_SPACE&&kh_armed)kh_key_tap=1;
#endif
                if (!e.key.repeat && escape_return && e.key.key == SDLK_ESCAPE) { running=0; break; }
                if (!e.key.repeat && e.key.key == SDLK_F11) {
                    bool is_fullscreen = (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
                    if (!SDL_SetWindowFullscreen(win, !is_fullscreen))
                        LOG("fullscreen: %s", SDL_GetError());
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: {
#ifndef __ANDROID__
                if(e.button.button==SDL_BUTTON_LEFT){kh_pad_suspend(c);kh_mouse_down=1;}
#endif
                float x = e.button.x, y = e.button.y;
                if (e.button.button == SDL_BUTTON_LEFT && !down && map_window_pointer(win, &x, &y)) {
                    uint32_t t[3] = {fbits(x), fbits(y), 0};
                    call_entry(c, "MainActivity_NDKtouchesBegan", 3, t);
                    last_x = raw_x = x;
                    last_y = raw_y = y;
                    down = 1;
                }
                break;
            }
            case SDL_EVENT_MOUSE_MOTION: {
#ifndef __ANDROID__
                if(SDL_fabsf(e.motion.xrel)+SDL_fabsf(e.motion.yrel)>=4.0f)kh_pad_suspend(c);
#endif
                float x = e.motion.x, y = e.motion.y;
                if (down && map_window_pointer(win, &x, &y)) {
                    frog_drag_move(x,y,&raw_x,&raw_y,&last_x,&last_y,drag_gain,g_screen_w,g_screen_h);
                    uint32_t t[3] = {fbits(last_x), fbits(last_y), 0};
                    call_entry(c, "MainActivity_NDKtouchesMoved", 3, t);
                }
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_UP:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
            case SDL_EVENT_WINDOW_RESIZED:
#ifndef __ANDROID__
                if(e.type!=SDL_EVENT_MOUSE_BUTTON_UP||e.button.button==SDL_BUTTON_LEFT)kh_mouse_down=0;
                if(e.type!=SDL_EVENT_MOUSE_BUTTON_UP)kh_pad_suspend(c);
#endif
                if (down && (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_RESIZED || e.button.button == SDL_BUTTON_LEFT)) {
                    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                        float x = e.button.x, y = e.button.y;
                        if (map_window_pointer(win, &x, &y)) frog_drag_move(x,y,&raw_x,&raw_y,&last_x,&last_y,drag_gain,g_screen_w,g_screen_h);
                    }
                    uint32_t t[3] = {fbits(last_x), fbits(last_y), 0};
                    call_entry(c, "MainActivity_NDKtouchesEnded", 3, t);
                    down = 0;
                }
                break;
            }
        }
#ifndef __ANDROID__
        if(running&&!n_taps&&!g_offscreen&&kh_pad_step(c,win))running=0;
        if(!running||g_quit_requested)kh_pad_release(c);
#endif
        /* --tap=FRAME:X,Y / --drag=FRAME:X1,Y1,X2,Y2: scripted touches fed
         * straight to the game (began; for a drag, moves over len frames;
         * ended), so test runs need no OS input */
        for (int i = 0; i < n_taps; i++) {
            struct Tap *t = &taps[i];
            int k = frame - t->frame;
            if (k < 0 || k > t->len + 1) continue;
            float u = t->len ? (float)(k > t->len ? t->len : k) / (float)t->len : 0.0f;
            uint32_t a[3] = {fbits(t->x + (t->x2 - t->x) * u), fbits(t->y + (t->y2 - t->y) * u), 0};
            call_entry(c, k == 0 ? "MainActivity_NDKtouchesBegan" : k == t->len + 1 ? "MainActivity_NDKtouchesEnded" : "MainActivity_NDKtouchesMoved", 3, a);
        }
        if (!running) { if (down) { uint32_t t[3]={fbits(last_x),fbits(last_y),0}; call_entry(c,"MainActivity_NDKtouchesEnded",3,t); down=0; } break; }
        call_entry(c, "GLRenderer_NDKonDrawFrame", 0, NULL);
        frame++;
        if (shot_every && frame % shot_every == 0) {
            /* read back before the swap so it works unfocused/occluded */
            SDL_Surface *sf = SDL_CreateSurface(g_screen_w, g_screen_h, SDL_PIXELFORMAT_ABGR8888);
            extern void gl_read_pixels(int w, int h, void *px);
            gl_read_pixels(g_screen_w, g_screen_h, sf->pixels);
            SDL_FlipSurface(sf, SDL_FLIP_VERTICAL);
            char p[1024]; snprintf(p, sizeof p, "%s/frame_%05d.bmp", shot_dir ? shot_dir : ".", frame);
            SDL_SaveBMP(sf, p);
            SDL_DestroySurface(sf);
            if (getenv("FROG_TEXDUMP")) { extern void gl_debug_textures(void); gl_debug_textures(); }
        }
        extern void gl_present_guest(SDL_Window *win, int w, int h);
        if (!g_offscreen) gl_present_guest(win, g_screen_w, g_screen_h);
        gl_swap();
    }
    LOG("save: begin game checkpoint");
#ifndef __ANDROID__
    kh_pad_close(c);
#endif
    call_entry(c, "MainActivity_NDKsaveState", 0, NULL);
    LOG("save: game checkpoint returned");
    call_entry(c, "MainActivity_NDKonPause", 0, NULL);
    if (g_quit_requested) LOG("quit: the game called finish at frame %d", frame);
    LOG("exit");
#ifdef __ANDROID__
    extern bool frog_guest_workers_shutdown(void);
    bool threads_stopped=frog_guest_workers_shutdown();
    bool egl_stopped=frog_egl_workers_shutdown();
    if (!threads_stopped || !egl_stopped) {
        /* The guest save and pause have already completed. Retire this dedicated
           game process rather than destroying live SDL objects under workers. */
        LOG("normal exit: guest workers still active; retiring isolated game process after save/pause");
        fflush(NULL); _Exit(EXIT_SUCCESS);
    }
#endif
    SDL_Quit();
    return 0;
}
