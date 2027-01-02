/* GLESv2 imports on desktop OpenGL (compatibility profile).
 *
 * The game is pure 2D, never creates buffer objects and draws from client-side
 * vertex arrays, which a compatibility context still accepts; pointers are
 * guest addresses and are translated to g_mem here. Shaders are GLSL ES 1.00
 * and are rewritten to GLSL 1.20 (precision statements dropped). */
#include "runtime.h"
#include "frog_display.h"
extern int g_fill_screen;
#ifdef __ANDROID__
#include <GLES3/gl3.h>
#include "android_egl_workers.h"
#else
#include <SDL3/SDL_opengl.h>
#ifdef __linux__
#include "android_egl_workers.h"
#endif
#endif
#include <stdio.h>
#include <stdlib.h>

#define IMP(name) void imp_##name(CPU *c)
#define U(i) arg(c, i)
#define FL(i) argf(c, i)

/* Entry points past GL 1.1 come from the driver. */
#define GLFUNCS(X) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLBLENDEQUATIONPROC, glBlendEquation) \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation) \
    X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage) \
    X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLUNIFORM2FPROC, glUniform2f) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLVALIDATEPROGRAMPROC, glValidateProgram) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)

#define DECL(type, name) static type p_##name;
GLFUNCS(DECL)

/* ---- context: WGL directly on the SDL window (the SDL3 build in use has no
 * OpenGL backend). A legacy wglCreateContext gives the driver's highest
 * compatibility-profile version, which is what we want. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static HDC hdc;
static HGLRC hglrc;
#define NWORKER_CTX 8
static HGLRC worker_ctx[NWORKER_CTX];
static int n_worker_ctx;
static SDL_AtomicInt next_worker_ctx;
void gl_create(SDL_Window *win)
{
    HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!hwnd) fatal("no native window handle");
    hdc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd = {sizeof pfd, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                 PFD_TYPE_RGBA, 32, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 16, 8, 0, PFD_MAIN_PLANE, 0, 0, 0, 0};
    int pf = ChoosePixelFormat(hdc, &pfd);
    if (!pf || !SetPixelFormat(hdc, pf, &pfd)) fatal("no OpenGL pixel format");
    hglrc = wglCreateContext(hdc);
    if (!hglrc) fatal("could not create an OpenGL context");
    /* Worker contexts must be shared now: NVIDIA's wglShareLists fails with
     * ERROR_BUSY once the main context is current on another thread. */
    for (int i = 0; i < NWORKER_CTX; i++) {
        HGLRC w = wglCreateContext(hdc);
        if (w && wglShareLists(hglrc, w)) worker_ctx[n_worker_ctx++] = w;
        else { LOG("GL: could not share worker context %d (%lu)", i, GetLastError()); if (w) wglDeleteContext(w); }
    }
    if (!wglMakeCurrent(hdc, hglrc)) fatal("could not make the OpenGL context current");
    typedef BOOL (WINAPI *SwapFn)(int);
    SwapFn swap = (SwapFn)(void *)wglGetProcAddress("wglSwapIntervalEXT");
    if (swap) swap(1);
}
int g_gl_frame;
extern int g_offscreen;
void gl_swap(void)
{
    if (g_offscreen) {
        /* no vsync without a visible swap: pace to 60 Hz so frame-numbered
         * test taps line up with the game's wall-clock timing */
        static Uint64 next;
        glFlush();
        Uint64 now = SDL_GetTicksNS();
        if (!next || now > next + 100000000ull) next = now;
        next += 16666667ull;
        if (next > now) SDL_DelayPrecise(next - now);
    } else SwapBuffers(hdc);
    g_gl_frame++;
}
/* The game loads textures on worker threads (SceneGame::ThreadCreateResource),
 * as Android's shared EGL context allowed. Give each guest thread its own
 * context, from a pool shared with the main one when it was created. */
void gl_thread_attach(void)
{
    if (!hglrc || wglGetCurrentContext()) return;
    int i = SDL_AddAtomicInt(&next_worker_ctx, 1);
    if (i >= n_worker_ctx) { LOG("GL: out of worker contexts (%d threads)", i + 1); return; }
    if (!wglMakeCurrent(hdc, worker_ctx[i])) LOG("GL: worker context %d not current (%lu)", i, GetLastError());
}
static void *getproc(const char *name)
{
    void *p = (void *)wglGetProcAddress(name);
    if (!p || p == (void *)1 || p == (void *)2 || p == (void *)3 || p == (void *)-1)
        p = (void *)GetProcAddress(GetModuleHandleA("opengl32.dll"), name);
    return p;
}
#else
static SDL_GLContext ctx;
static SDL_Window *gwin;
int g_gl_frame;
void gl_create(SDL_Window *win) {
    gwin = win; ctx = SDL_GL_CreateContext(win);
    if (!ctx) fatal("OpenGL: %s", SDL_GetError());
#if defined(__ANDROID__) || defined(__linux__)
    if (!frog_egl_workers_init()) fatal("Shared EGL worker context unavailable");
#endif
    SDL_GL_SetSwapInterval(1);
}
void gl_swap(void) { SDL_GL_SwapWindow(gwin); g_gl_frame++; }
static void *getproc(const char *name) { return (void *)SDL_GL_GetProcAddress(name); }
void gl_thread_attach(void) {
#if defined(__ANDROID__) || defined(__linux__)
    if (!frog_egl_workers_attach()) fatal("EGL worker attach failed");
#endif
}
#endif

#ifndef __ANDROID__
static void APIENTRY gl_debug_cb(GLenum src, GLenum type, GLuint id, GLenum sev, GLsizei len, const GLchar *msg, const void *u)
{
    (void)src; (void)id; (void)len; (void)u;
    if (type != GL_DEBUG_TYPE_ERROR && sev != GL_DEBUG_SEVERITY_HIGH) return;
    CPU *c = cpu_current();
    LOG("GL debug: %s (guest lr %08X)", msg, c ? c->r[14] : 0);
}

#endif
void gl_init(void)
{
#define LOAD(type, name) \
    p_##name = (type)getproc(#name); \
    if (!p_##name) fatal("OpenGL driver lacks " #name);
    GLFUNCS(LOAD)
    LOG("GL: %s / %s", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
#ifndef __ANDROID__
    if (getenv("FROG_GLDEBUG")) {
        PFNGLDEBUGMESSAGECALLBACKPROC cb = (PFNGLDEBUGMESSAGECALLBACKPROC)getproc("glDebugMessageCallback");
        if (cb) {
            glEnable(GL_DEBUG_OUTPUT);
            glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            cb(gl_debug_cb, NULL);
        }
    }
#endif
}

static void *gp(uint32_t a) { return a ? (void *)(g_mem + a) : NULL; }

/* Guest framebuffer zero always names the fixed-size game surface. */
int g_offscreen;
static GLuint off_fbo;
static GLuint default_fb(void) { return off_fbo; }
void gl_guest_surface_init(int w, int h)
{
    GLuint rb[2];
    p_glGenFramebuffers(1, &off_fbo);
    p_glGenRenderbuffers(2, rb);
    p_glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);
    p_glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    p_glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
    p_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    p_glBindRenderbuffer(GL_RENDERBUFFER, 0);
    p_glBindFramebuffer(GL_FRAMEBUFFER, off_fbo);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        fatal("could not create the guest framebuffer");
    LOG("GL: guest surface %dx%d framebuffer %u", w, h, off_fbo);
}

void gl_present_guest(SDL_Window *win, int w, int h)
{
    int pixels_w = 0, pixels_h = 0;
    if (!SDL_GetWindowSizeInPixels(win, &pixels_w, &pixels_h)) return;
    FrogViewport v = frog_display_viewport(pixels_w, pixels_h, w, h, g_fill_screen);
    if (v.w <= 0 || v.h <= 0) return;

    GLint read_fb, draw_fb;
    GLfloat clear_color[4];
    GLboolean color_mask[4];
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fb);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_color);
    glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);

    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, off_fbo);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    const int bottom = pixels_h - v.y - v.h;
    p_glBlitFramebuffer(0, 0, w, h, v.x, bottom, v.x + v.w, bottom + v.h,
                        GL_COLOR_BUFFER_BIT, GL_LINEAR);

#ifndef __ANDROID__
    extern int kh_pad_visible,kh_pad_touching;
    extern float kh_pad_x,kh_pad_y;
    if(kh_pad_visible){
        GLint old_box[4];glGetIntegerv(GL_SCISSOR_BOX,old_box);
        int cx=v.x+1+(int)((v.w-3)*kh_pad_x);
        int cy=bottom+v.h-2-(int)((v.h-3)*kh_pad_y);
        int radius=v.h/90;if(radius<5)radius=5;if(radius>18)radius=18;
        glEnable(GL_SCISSOR_TEST);
        for(int dy=-radius;dy<=radius;dy++){
            int yy=cy+dy;if(yy<bottom||yy>=bottom+v.h)continue;
            for(int dx=-radius;dx<=radius;dx++){
                int xx=cx+dx;if(xx<v.x||xx>=v.x+v.w)continue;
                int rr=dx*dx+dy*dy;
                if(rr>radius*radius||rr<(radius-3)*(radius-3))continue;
                if(rr>(radius-1)*(radius-1))glClearColor(0,0,0,1);
                else if(kh_pad_touching)glClearColor(.65f,.87f,.47f,1);
                else glClearColor(1,1,1,1);
                glScissor(xx,yy,1,1);glClear(GL_COLOR_BUFFER_BIT);
            }
        }
        glScissor(old_box[0],old_box[1],old_box[2],old_box[3]);
        glDisable(GL_SCISSOR_TEST);
    }
#endif

    glClearColor(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
    glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_fb);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw_fb);
}

IMP(glActiveTexture) { p_glActiveTexture(U(0)); }
IMP(glAttachShader) { p_glAttachShader(U(0), U(1)); }
IMP(glBindAttribLocation) { if (getenv("FROG_GLDEBUG")) LOG("GL: bind attrib %u %u %s", U(0), U(1), gstr(U(2))); p_glBindAttribLocation(U(0), U(1), gstr(U(2))); }
IMP(glBindFramebuffer) { p_glBindFramebuffer(U(0), U(1) ? U(1) : default_fb()); }
IMP(glBindRenderbuffer) { p_glBindRenderbuffer(U(0), U(1)); }
IMP(glBindTexture) { glBindTexture(U(0), U(1)); }
IMP(glBlendEquation) { p_glBlendEquation(U(0)); }
IMP(glBlendFunc) { glBlendFunc(U(0), U(1)); }
IMP(glClear) { glClear(U(0)); }
IMP(glClearColor) { glClearColor(FL(0), FL(1), FL(2), FL(3)); }
IMP(glCompileShader)
{
    p_glCompileShader(U(0));
    GLint ok = 0;
    p_glGetShaderiv(U(0), GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]; p_glGetShaderInfoLog(U(0), sizeof log, NULL, log);
        LOG("GL: shader %u failed to compile:\n%s", U(0), log);
    }
}
IMP(glCreateProgram) { c->r[0] = p_glCreateProgram(); }
IMP(glCreateShader) { c->r[0] = p_glCreateShader(U(0)); }
IMP(glDeleteFramebuffers) { p_glDeleteFramebuffers((GLsizei)U(0), (GLuint *)gp(U(1))); }
IMP(glDeleteProgram) { p_glDeleteProgram(U(0)); }
IMP(glDeleteRenderbuffers) { p_glDeleteRenderbuffers((GLsizei)U(0), (GLuint *)gp(U(1))); }
IMP(glDeleteShader) { p_glDeleteShader(U(0)); }
IMP(glDeleteTextures) { glDeleteTextures((GLsizei)U(0), (GLuint *)gp(U(1))); }
IMP(glDisable) { glDisable(U(0)); }
IMP(glDisableVertexAttribArray) { p_glDisableVertexAttribArray(U(0)); }
extern int g_gl_frame;
static uint32_t dbg_attr_ptr[3];
static float F32(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static void dbg_draw(const char *what, uint32_t mode, uint32_t first, uint32_t count)
{
    static int n;
    const char *df = getenv("FROG_DRAWFRAME"); /* log every draw of this one frame */
    if (df) { if (g_gl_frame != atoi(df)) return; }
    else if (!getenv("FROG_GLDEBUG") || n++ % 97) return;
    GLint tex = 0, prog = 0, unit = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    GLint bs = 0, bd = 0, fb = 0;
    glGetIntegerv(GL_BLEND_SRC_RGB, &bs); glGetIntegerv(GL_BLEND_DST_RGB, &bd); glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    LOG("GL: %s mode %x first %u count %u prog %d tex %d unit %x blend %d %x/%x fb %d", what, mode, first, count, prog, tex, unit,
        glIsEnabled(GL_BLEND), bs, bd, fb);
    for (uint32_t i = 0; i < 4 && dbg_attr_ptr[0]; i++) {
        uint32_t v = dbg_attr_ptr[0] + (first + i) * 20;
        uint32_t vc = dbg_attr_ptr[1] + (first + i) * 20, vt = dbg_attr_ptr[2] + (first + i) * 20;
        float x = F32(ld32(v)), y = F32(ld32(v + 4)), u = F32(ld32(vt)), w = F32(ld32(vt + 4));
        uint32_t col = ld32(vc);
        LOG("  v%u pos %.1f,%.1f col %08X uv %.3f,%.3f (offs %d %d)", i, x, y, col, u, w,
            (int)(dbg_attr_ptr[1] - dbg_attr_ptr[0]), (int)(dbg_attr_ptr[2] - dbg_attr_ptr[0]));
    }
}
IMP(glDrawArrays) { dbg_draw("drawArrays", U(0), U(1), U(2)); glDrawArrays(U(0), (GLint)U(1), (GLsizei)U(2)); }
IMP(glDrawElements) { glDrawElements(U(0), (GLsizei)U(1), U(2), gp(U(3))); }
IMP(glEnable) { glEnable(U(0)); }
IMP(glEnableVertexAttribArray) { p_glEnableVertexAttribArray(U(0)); }
IMP(glFramebufferRenderbuffer) { p_glFramebufferRenderbuffer(U(0), U(1), U(2), U(3)); }
IMP(glFramebufferTexture2D) { if (getenv("FROG_GLDEBUG")) LOG("GL: glFramebufferTexture2D(%x, %x, %x, %u, %u)", U(0), U(1), U(2), U(3), U(4)); p_glFramebufferTexture2D(U(0), U(1), U(2), U(3), (GLint)U(4)); }
IMP(glGenFramebuffers) { p_glGenFramebuffers((GLsizei)U(0), (GLuint *)gp(U(1))); }
IMP(glGenRenderbuffers) { p_glGenRenderbuffers((GLsizei)U(0), (GLuint *)gp(U(1))); }
IMP(glGenTextures) { glGenTextures((GLsizei)U(0), (GLuint *)gp(U(1))); }
IMP(glGetError) { c->r[0] = glGetError(); if (c->r[0] && getenv("FROG_GLDEBUG")) LOG("GL: glGetError -> %x (lr %08X)", c->r[0], c->r[14]); }
IMP(glGetProgramInfoLog) { p_glGetProgramInfoLog(U(0), (GLsizei)U(1), (GLsizei *)gp(U(2)), (GLchar *)gp(U(3))); }
IMP(glGetProgramiv) { p_glGetProgramiv(U(0), U(1), (GLint *)gp(U(2))); }
IMP(glGetShaderiv) { p_glGetShaderiv(U(0), U(1), (GLint *)gp(U(2))); }
IMP(glGetUniformLocation) { c->r[0] = (uint32_t)p_glGetUniformLocation(U(0), gstr(U(1))); }
IMP(glLinkProgram)
{
    p_glLinkProgram(U(0));
    if (getenv("FROG_GLDEBUG")) {
        static const char *names[] = {"position", "color", "texcoord"};
        for (int i = 0; i < 3; i++) LOG("GL: program %u attrib %s -> %d", U(0), names[i], p_glGetAttribLocation(U(0), names[i]));
    }
}
IMP(glPixelStorei) { glPixelStorei(U(0), (GLint)U(1)); }
IMP(glRenderbufferStorage) { if (getenv("FROG_GLDEBUG")) LOG("GL: glRenderbufferStorage(%x, %x, %u, %u)", U(0), U(1), U(2), U(3)); p_glRenderbufferStorage(U(0), U(1), (GLsizei)U(2), (GLsizei)U(3)); }
IMP(glTexImage2D)
{
    GLint ifmt = (GLint)U(2);
    glTexImage2D(U(0), (GLint)U(1), ifmt, (GLsizei)U(3), (GLsizei)U(4), (GLint)U(5), U(6), U(7), gp(U(8)));
}
IMP(glTexParameteri) { glTexParameteri(U(0), U(1), (GLint)U(2)); }
IMP(glUniform1i) { p_glUniform1i((GLint)U(0), (GLint)U(1)); }
IMP(glUniform2f) { p_glUniform2f((GLint)U(0), FL(1), FL(2)); }
IMP(glUseProgram) { p_glUseProgram(U(0)); }
IMP(glValidateProgram) { p_glValidateProgram(U(0)); }
IMP(glVertexAttribPointer)
{
    if (getenv("FROG_GLDEBUG")) {
        static uint32_t seen[64][4]; static int nseen;
        uint32_t k[4] = {U(0), U(1), U(2) | U(3) << 16, U(4)};
        int found = 0;
        for (int i = 0; i < nseen; i++) if (!memcmp(seen[i], k, sizeof k)) found = 1;
        if (!found && nseen < 64) { memcpy(seen[nseen++], k, sizeof k); LOG("GL: attrib %u size %u type %x norm %u stride %u", U(0), U(1), U(2), U(3), U(4)); }
    }
    if (U(0) < 3) dbg_attr_ptr[U(0)] = U(5);
    p_glVertexAttribPointer(U(0), (GLint)U(1), U(2), (GLboolean)U(3), (GLsizei)U(4), gp(U(5))); }
IMP(glViewport) { glViewport((GLint)U(0), (GLint)U(1), (GLsizei)U(2), (GLsizei)U(3)); }

/* GLSL ES 1.00 -> GLSL 1.20: drop precision statements, neutralise precision
 * qualifiers, and blank non-ASCII bytes (the sources carry Japanese comments). */
IMP(glShaderSource)
{
    uint32_t shader = U(0), count = U(1), strs = U(2), lens = U(3);
    size_t total = 0;
    for (uint32_t i = 0; i < count; i++) {
        int32_t l = lens ? (int32_t)ld32(lens + 4 * i) : -1;
        total += l < 0 ? strlen(gstr(ld32(strs + 4 * i))) : (size_t)l;
    }
#ifdef __ANDROID__
    static const char head[] = "";
#else
    static const char head[] = "#version 120\n#define lowp\n#define mediump\n#define highp\n";
#endif
    char *src = (char *)malloc(sizeof head + total + 1);
    strcpy(src, head);
    char *o = src + strlen(head);
    for (uint32_t i = 0; i < count; i++) {
        const char *s = gstr(ld32(strs + 4 * i));
        int32_t l = lens ? (int32_t)ld32(lens + 4 * i) : -1;
        size_t n = l < 0 ? strlen(s) : (size_t)l;
        memcpy(o, s, n);
        o += n;
    }
    *o = 0;
    for (char *p = src; *p; p++) if ((unsigned char)*p >= 0x80) *p = ' ';
#ifndef __ANDROID__
    for (char *p = strstr(src, "precision"); p; p = strstr(p, "precision")) {
        /* only whole statements at line start (also inside // comments, harmless) */
        char *semi = strchr(p, ';');
        if (!semi) break;
        memset(p, ' ', (size_t)(semi - p + 1));
    }
#endif
    if (getenv("FROG_GLDEBUG")) LOG("GL: shader %u source:\n%s", shader, src);
    const GLchar *one = src;
    p_glShaderSource(shader, 1, &one, NULL);
    free(src);
}

/* Host-side helper for the TextureLoader JNI shim. */
uint32_t gl_upload_rgba(const uint8_t *px, int w, int h)
{
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glFlush(); /* make it visible to the render thread's context */
    return t;
}

void gl_read_pixels(int w, int h, void *px)
{
    GLint fb = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    p_glBindFramebuffer(GL_FRAMEBUFFER, default_fb());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(off_fbo ? GL_COLOR_ATTACHMENT0 : GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    p_glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
}

void gl_finish(void) { glFinish(); }

/* Debug (FROG_TEXDUMP=1): size and mean RGBA of the first textures, as the
 * render thread's context sees them. */
#ifndef __ANDROID__
void gl_debug_textures(void)
{
    GLint old = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
    for (GLuint t = 1; t <= 40; t++) {
        if (!glIsTexture(t)) continue;
        glBindTexture(GL_TEXTURE_2D, t);
        GLint w = 0, h = 0, minf = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &minf);
        double s[4] = {0};
        if (w > 0 && h > 0) {
            uint8_t *px = (uint8_t *)malloc((size_t)w * h * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
            for (size_t i = 0; i < (size_t)w * h; i++) for (int k = 0; k < 4; k++) s[k] += px[i * 4 + k];
            free(px);
            for (int k = 0; k < 4; k++) s[k] /= (double)w * h;
        }
        LOG("texdump: %u %dx%d min %x mean %.0f %.0f %.0f %.0f", t, w, h, minf, s[0], s[1], s[2], s[3]);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)old);
}

#else
/* Optional desktop debug command, not part of the gameplay renderer. */
void gl_debug_textures(void) {
    LOG("Texture dump diagnostic unavailable on GLES; rendering unchanged");
}
#endif