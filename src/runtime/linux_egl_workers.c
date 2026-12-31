/* RECOMPILED BY KILLERS' HEAVEN, 2026
 * Linux desktop EGL worker context helper; host-only, independent of game data.
 * Initialise with the main SDL EGL context current. Join ALL workers before
 * shutdown or replacing the main context (including Android surface recovery).
 * No global SDL context ownership is transferred to this module.
 */
#include <EGL/egl.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdbool.h>

typedef struct { EGLDisplay dpy; EGLContext ctx; EGLSurface surface; } Worker;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t key;
static bool key_ready, running;
static unsigned outstanding;
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext share = EGL_NO_CONTEXT;
static EGLConfig config;


static void worker_destroy(void *ptr) {
    Worker *w = ptr;
    if (!w) return;
    if (eglGetCurrentContext() == w->ctx)
        (void)eglMakeCurrent(w->dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    (void)eglDestroyContext(w->dpy, w->ctx);
    (void)eglDestroySurface(w->dpy, w->surface);
    free(w);
    pthread_mutex_lock(&lock);
    --outstanding;
    pthread_mutex_unlock(&lock);
}

/* Returns false, not a fake success, if the selected EGL config cannot
 * support a shared pbuffer context. The main thread must stop launch. */
bool frog_egl_workers_init(void) {
    bool ok = false;
    pthread_mutex_lock(&lock);
    if (running) goto done;
    EGLDisplay d = eglGetCurrentDisplay();
    EGLContext c = eglGetCurrentContext();
    EGLint id = 0, api = 0, count = 0, surface = 0;
    EGLConfig cfg;
    if (d == EGL_NO_DISPLAY || c == EGL_NO_CONTEXT ||
        !eglQueryContext(d, c, EGL_CONFIG_ID, &id) ||
        !eglQueryContext(d, c, EGL_CONTEXT_CLIENT_TYPE, &api) ||
        api != EGL_OPENGL_API) goto done;
    const EGLint attrs[] = { EGL_CONFIG_ID, id, EGL_NONE };
    if (!eglChooseConfig(d, attrs, &cfg, 1, &count) || count != 1 ||
        !eglGetConfigAttrib(d, cfg, EGL_SURFACE_TYPE, &surface) ||
        !(surface & EGL_PBUFFER_BIT)) goto done;
    if (!key_ready) {
        if (pthread_key_create(&key, worker_destroy) != 0) goto done;
        key_ready = true;
    }
    display = d; share = c; config = cfg; running = true;
    ok = true;
done:
    pthread_mutex_unlock(&lock);
    return ok;
}

bool frog_egl_workers_attach(void) {
    bool ok = false;
    pthread_mutex_lock(&lock);
    if (!running) goto done;
    Worker *prior = pthread_getspecific(key);
    if (prior) {
        ok = eglGetCurrentContext() == prior->ctx;
        goto done;
    }
    if (eglGetCurrentDisplay() == display && eglGetCurrentContext() == share) {
        ok = true; goto done;
    }
    /* Never replace an unrelated current context. */
    if (eglGetCurrentContext() != EGL_NO_CONTEXT) goto done;
    Worker *w = calloc(1, sizeof *w);
    if (!w) goto done;
    w->dpy = display;
    const EGLint pa[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    const EGLint ca[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT, EGL_NONE };
    w->surface = EGL_NO_SURFACE; w->ctx = EGL_NO_CONTEXT;
    if (!eglBindAPI(EGL_OPENGL_API)) goto fail;
    w->surface = eglCreatePbufferSurface(display, config, pa);
    if (w->surface == EGL_NO_SURFACE) goto fail;
    w->ctx = eglCreateContext(display, config, share, ca);
    if (w->ctx == EGL_NO_CONTEXT) goto fail;
    if (!eglMakeCurrent(display, w->surface, w->surface, w->ctx)) goto fail;
    if (pthread_setspecific(key, w) != 0) {
        (void)eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        goto fail;
    }
    ++outstanding;
    ok = true;
    goto done;
fail:
    if (w->ctx != EGL_NO_CONTEXT) (void)eglDestroyContext(display, w->ctx);
    if (w->surface != EGL_NO_SURFACE) (void)eglDestroySurface(display, w->surface);
    free(w);
done:
    pthread_mutex_unlock(&lock);
    return ok;
}

void frog_egl_workers_detach(void) {
    pthread_mutex_lock(&lock);
    Worker *w = key_ready ? pthread_getspecific(key) : NULL;
    if (w && pthread_setspecific(key, NULL) != 0) w = NULL;
    pthread_mutex_unlock(&lock);
    if (w) worker_destroy(w);
}

bool frog_egl_workers_shutdown(void) {
    pthread_mutex_lock(&lock);
    if (outstanding != 0) { pthread_mutex_unlock(&lock); return false; }
    running = false; display = EGL_NO_DISPLAY; share = EGL_NO_CONTEXT;
    pthread_mutex_unlock(&lock);
    return true;
}

