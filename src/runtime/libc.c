/* Bionic libc / libm / libdl / liblog / pthread imports, on guest memory.
 * Each imp_<name>(CPU*) takes AAPCS arguments from r0-r3 and the guest stack
 * and returns in r0 (r0:r1 for 64-bit and double results). */
#include "runtime.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define IMP(name) void imp_##name(CPU *c)

/* ---- printf family ----------------------------------------------------
 * Arguments come either from the call's own registers/stack (printf,
 * sprintf, ...) or from an EABI va_list, which is a plain pointer. */
typedef struct { CPU *c; int idx; uint32_t ap; } Args;

static uint32_t next32(Args *a) { if (a->ap) { uint32_t v = ld32(a->ap); a->ap += 4; return v; } return arg(a->c, a->idx++); }
static uint64_t next64(Args *a)
{
    if (a->ap) { a->ap = (a->ap + 7) & ~7u; uint64_t v = ld32(a->ap) | (uint64_t)ld32(a->ap + 4) << 32; a->ap += 8; return v; }
    a->idx = (a->idx + 1) & ~1; /* doubles and long longs take an even register pair / 8-aligned slot */
    uint64_t v = arg(a->c, a->idx) | (uint64_t)arg(a->c, a->idx + 1) << 32;
    a->idx += 2;
    return v;
}

/* Format guest fmt into host buffer out (size n). Returns the full length. */
static int gformat(char *out, size_t n, uint32_t fmt, Args *a)
{
    size_t o = 0;
    const char *f = gstr(fmt);
#define PUT(ch) do { if (o + 1 < n) out[o] = (ch); o++; } while (0)
    while (*f) {
        if (*f != '%') { PUT(*f++); continue; }
        const char *start = f++;
        if (*f == '%') { PUT('%'); f++; continue; }
        while (*f && strchr("-+ #0", *f)) f++;
        if (*f == '*') f++; else while (*f >= '0' && *f <= '9') f++;
        if (*f == '.') { f++; if (*f == '*') f++; else while (*f >= '0' && *f <= '9') f++; }
        int ll = 0, l = 0;
        while (*f == 'l' || *f == 'h' || *f == 'z' || *f == 'j' || *f == 't' || *f == 'L' || *f == 'q') {
            if (*f == 'l') { if (l) ll = 1; l = 1; } else if (*f == 'q' || *f == 'j') ll = 1;
            f++;
        }
        char conv = *f ? *f++ : 0;
        /* rebuild the spec for the host printf, resolving '*' from the guest args */
        char spec[64]; size_t sl = 0;
        for (const char *p = start; p < f && sl < sizeof spec - 16; p++) {
            if (*p == '*') { sl += (size_t)snprintf(spec + sl, sizeof spec - sl, "%d", (int32_t)next32(a)); continue; }
            if (*p == 'l' || *p == 'h' || *p == 'z' || *p == 'j' || *p == 't' || *p == 'L' || *p == 'q') continue;
            spec[sl++] = *p;
        }
        spec[sl] = 0;
        char tmp[512]; int len = 0;
        switch (conv) {
        case 'd': case 'i': {
            if (ll) { spec[sl - 1] = 0; strcat(spec, "lld"); len = snprintf(tmp, sizeof tmp, spec, (long long)next64(a)); }
            else len = snprintf(tmp, sizeof tmp, spec, (int)(int32_t)next32(a));
            break;
        }
        case 'u': case 'x': case 'X': case 'o': case 'c': {
            if (ll) { char cv[4] = {'l', 'l', conv, 0}; spec[sl - 1] = 0; strcat(spec, cv); len = snprintf(tmp, sizeof tmp, spec, (unsigned long long)next64(a)); }
            else len = snprintf(tmp, sizeof tmp, spec, (unsigned)next32(a));
            break;
        }
        case 'p': len = snprintf(tmp, sizeof tmp, "0x%x", next32(a)); break;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            uint64_t v = next64(a); double d; memcpy(&d, &v, 8);
            len = snprintf(tmp, sizeof tmp, spec, d);
            break;
        }
        case 's': {
            uint32_t s = next32(a);
            len = snprintf(tmp, sizeof tmp, spec, s ? gstr(s) : "(null)");
            break;
        }
        default: len = 0; break;
        }
        if (len > (int)sizeof tmp - 1) len = (int)sizeof tmp - 1;
        for (int i = 0; i < len; i++) PUT(tmp[i]);
    }
    if (n) out[o < n ? o : n - 1] = 0;
    return (int)o;
#undef PUT
}

static void out_line(FILE *f, const char *prefix, const char *s)
{
    fputs(prefix, f);
    fputs(s, f);
    size_t n = strlen(s);
    if (!n || s[n - 1] != '\n') fputc('\n', f);
}

IMP(printf) { char b[4096]; Args a = {c, 1, 0}; int n = gformat(b, sizeof b, c->r[0], &a); fputs(b, stdout); c->r[0] = (uint32_t)n; }
IMP(sprintf) { char b[8192]; Args a = {c, 2, 0}; int n = gformat(b, sizeof b, c->r[1], &a); memcpy(gstr(c->r[0]), b, strlen(b) + 1); c->r[0] = (uint32_t)n; }
IMP(vsprintf) { char b[8192]; Args a = {c, 0, c->r[2]}; int n = gformat(b, sizeof b, c->r[1], &a); memcpy(gstr(c->r[0]), b, strlen(b) + 1); c->r[0] = (uint32_t)n; }
IMP(__android_log_print)
{
    static const char *lv = "??VDIWEFS";
    char b[4096]; Args a = {c, 3, 0};
    gformat(b, sizeof b, c->r[2], &a);
    char pre[128];
    snprintf(pre, sizeof pre, "[%c/%s] ", c->r[0] < 9 ? lv[c->r[0]] : '?', c->r[1] ? gstr(c->r[1]) : "");
    out_line(stdout, pre, b);
    c->r[0] = 1;
}

/* ---- stdio over guest FILE handles ------------------------------------
 * __sF (stdin/stdout/stderr) is three 84-byte FILEs; fopen hands out small
 * guest tokens mapped to host FILE*. Save files land in the SDL pref path. */
#define MAX_FILES 64
static FILE *files[MAX_FILES];
static uint32_t file_token[MAX_FILES];
static SDL_Mutex *stdio_lock;

static FILE *hostfile(uint32_t g)
{
    uint32_t sF = 0;
    extern uint32_t loader_sF(void);
    sF = loader_sF();
    if (g == sF + 84) return stdout;
    if (g == sF + 168) return stderr;
    for (int i = 0; i < MAX_FILES; i++) if (file_token[i] == g && files[i]) return files[i];
    return NULL;
}

char g_save_dir[1024]; /* --savedir=DIR (test runs keep their own save and log) */
const char *save_dir(void)
{
    static char *dir;
    if (g_save_dir[0]) return g_save_dir;
    if (!dir) dir = SDL_GetPrefPath("killersheaven", "froggrav");
    return dir ? dir : "./";
}

IMP(fopen)
{
    const char *path = gstr(c->r[0]), *mode = gstr(c->r[1]);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char host[1024], m[8];
    int hlen = snprintf(host, sizeof host, "%s%s", save_dir(), base);
    int mlen = snprintf(m, sizeof m, "%s%s", mode, strchr(mode, 'b') ? "" : "b");
    c->r[0] = 0;
    if (hlen < 0 || hlen >= (int)sizeof host || mlen < 0 || mlen >= (int)sizeof m) return;
    SDL_LockMutex(stdio_lock);
    int slot = -1;
    for (int i=0; i<MAX_FILES; ++i) if (!files[i]) { slot=i; break; }
    if (slot<0) { SDL_UnlockMutex(stdio_lock); LOG("stdio: file table full"); return; }
    FILE *f = fopen(host, m);
    if (f) {
        files[slot]=f;
        if (!file_token[slot]) file_token[slot]=galloc_static(4);
        c->r[0]=file_token[slot];
    }
    SDL_UnlockMutex(stdio_lock);
    if (!f) LOG("stdio: open failed");
}
IMP(fclose)
{
    SDL_LockMutex(stdio_lock);
    for (int i=0; i<MAX_FILES; ++i) if (file_token[i]==c->r[0] && files[i]) {
        int rc=fclose(files[i]); files[i]=NULL; c->r[0]=(uint32_t)rc; SDL_UnlockMutex(stdio_lock); return;
    }
    SDL_UnlockMutex(stdio_lock); c->r[0]=(uint32_t)-1;
}
IMP(fwrite) { SDL_LockMutex(stdio_lock); FILE *f=hostfile(arg(c,3)); c->r[0]=f?(uint32_t)fwrite(gstr(c->r[0]),c->r[1],c->r[2],f):0; SDL_UnlockMutex(stdio_lock); }
IMP(fseek) { SDL_LockMutex(stdio_lock); FILE *f=hostfile(c->r[0]); c->r[0]=f?(uint32_t)fseek(f,(int32_t)c->r[1],(int)c->r[2]):(uint32_t)-1; SDL_UnlockMutex(stdio_lock); }
IMP(fprintf)
{
    char b[4096]; Args a={c,2,0}; int n=gformat(b,sizeof b,c->r[1],&a);
    SDL_LockMutex(stdio_lock); FILE *f=hostfile(c->r[0]);
    c->r[0]=(f && n>=0 && n<(int)sizeof b && fputs(b,f)!=EOF)?(uint32_t)n:(uint32_t)-1;
    SDL_UnlockMutex(stdio_lock);
}

/* ---- memory and strings ---- */
IMP(malloc) { c->r[0] = gmalloc(c->r[0]); }
IMP(calloc) { uint32_t n = c->r[0] * c->r[1]; uint32_t p = gmalloc(n); memset(gstr(p), 0, n); c->r[0] = p; }
IMP(realloc) { c->r[0] = grealloc(c->r[0], c->r[1]); }
IMP(free) { gfree(c->r[0]); }
IMP(memcpy) { memmove(gstr(c->r[0]), gstr(c->r[1]), c->r[2]); }
IMP(memset) { memset(gstr(c->r[0]), (int)c->r[1], c->r[2]); }
IMP(memcmp) { c->r[0] = (uint32_t)memcmp(gstr(c->r[0]), gstr(c->r[1]), c->r[2]); }
IMP(strlen) { c->r[0] = (uint32_t)strlen(gstr(c->r[0])); }
IMP(strcmp) { c->r[0] = (uint32_t)strcmp(gstr(c->r[0]), gstr(c->r[1])); }
IMP(strcpy) { strcpy(gstr(c->r[0]), gstr(c->r[1])); }
IMP(strncpy) { strncpy(gstr(c->r[0]), gstr(c->r[1]), c->r[2]); }
IMP(strcat) { strcat(gstr(c->r[0]), gstr(c->r[1])); }
IMP(strdup) { uint32_t n = (uint32_t)strlen(gstr(c->r[0])) + 1; uint32_t p = gmalloc(n); memcpy(gstr(p), gstr(c->r[0]), n); c->r[0] = p; }
IMP(strchr) { char *p = strchr(gstr(c->r[0]), (int)c->r[1]); c->r[0] = p ? (uint32_t)(p - (char *)g_mem) : 0; }
IMP(strrchr) { char *p = strrchr(gstr(c->r[0]), (int)c->r[1]); c->r[0] = p ? (uint32_t)(p - (char *)g_mem) : 0; }
IMP(strstr) { char *p = strstr(gstr(c->r[0]), gstr(c->r[1])); c->r[0] = p ? (uint32_t)(p - (char *)g_mem) : 0; }
IMP(atoi) { c->r[0] = (uint32_t)atoi(gstr(c->r[0])); }
IMP(strtod)
{
    char *end; const char *s = gstr(c->r[0]);
    double d = strtod(s, &end);
    if (c->r[1]) st32(c->r[1], c->r[0] + (uint32_t)(end - s));
    retd(c, d);
}

/* ---- math (soft-float ABI: floats in r0, doubles in r0:r1) ---- */
IMP(sin) { retd(c, sin(argd(c, 0))); }
IMP(cos) { retd(c, cos(argd(c, 0))); }
IMP(sinf) { retf(c, sinf(argf(c, 0))); }
IMP(cosf) { retf(c, cosf(argf(c, 0))); }
IMP(sqrtf) { retf(c, sqrtf(argf(c, 0))); }
IMP(log10f) { retf(c, log10f(argf(c, 0))); }

/* ---- time ---- */
IMP(clock) { c->r[0] = (uint32_t)(SDL_GetTicksNS() / 1000); } /* bionic CLOCKS_PER_SEC = 1000000 */
IMP(gettimeofday)
{
    SDL_Time t; SDL_GetCurrentTime(&t);
    if (c->r[0]) { st32(c->r[0], (uint32_t)(t / 1000000000)); st32(c->r[0] + 4, (uint32_t)(t % 1000000000 / 1000)); }
    c->r[0] = 0;
}
IMP(usleep) { SDL_DelayNS((uint64_t)c->r[0] * 1000); c->r[0] = 0; }

/* ---- process / runtime ---- */
IMP(abort) { fatal("guest called abort() (lr=%08X)", c->r[14]); }
IMP(raise) { fatal("guest raised signal %u (lr=%08X)", c->r[0], c->r[14]); }
IMP(__assert2) { fatal("guest assertion failed: %s:%u %s: %s", gstr(c->r[0]), c->r[1], gstr(c->r[2]), gstr(c->r[3])); }
IMP(__stack_chk_fail) { fatal("guest stack protector tripped (lr=%08X)", c->r[14]); }
IMP(__cxa_atexit) { c->r[0] = 0; }   /* the process exits without running guest destructors */
IMP(__aeabi_atexit) { c->r[0] = 0; }
IMP(__cxa_finalize) { (void)c; }
IMP(__gnu_Unwind_Find_exidx) { c->r[0] = 0; if (c->r[1]) st32(c->r[1], 0); }

/* ---- libdl: no other guest libraries exist; symbols resolve to imports ---- */
IMP(dlopen) { LOG("dlopen(%s)", c->r[0] ? gstr(c->r[0]) : "NULL"); c->r[0] = 0x7FFF0001u; }
IMP(dlclose) { c->r[0] = 0; }
IMP(dlsym)
{
    const char *name = gstr(c->r[1]);
    c->r[0] = import_lookup(name) ? import_thunk(name) : 0;
    LOG("dlsym(%s) -> %08X", name, c->r[0]);
}
IMP(close) { c->r[0] = 0; }

/* ---- pthreads on SDL ---------------------------------------------------
 * A guest pthread_mutex_t (4 bytes in bionic) holds an index into a host
 * mutex table, created lazily so static initialisers (0) work. */
#define MAX_MUTEX 1024
static SDL_Mutex *mutexes[MAX_MUTEX];
static int nmutex = 1;
static SDL_Mutex *global_lock;

static SDL_Mutex *gmutex(uint32_t m)
{
    uint32_t v = ld32(m);
    if (v & 0x80000000u) return mutexes[v & 0xFFFF];
    SDL_LockMutex(global_lock);
    v = ld32(m);
    if (!(v & 0x80000000u)) {
        if (nmutex >= MAX_MUTEX) fatal("too many guest mutexes");
        mutexes[nmutex] = SDL_CreateMutex();
        v = 0x80000000u | (uint32_t)nmutex++;
        st32(m, v);
    }
    SDL_UnlockMutex(global_lock);
    return mutexes[v & 0xFFFF];
}

IMP(pthread_mutex_init) { st32(c->r[0], 0); gmutex(c->r[0]); c->r[0] = 0; }
IMP(pthread_mutex_destroy) { c->r[0] = 0; }
IMP(pthread_mutex_lock) { SDL_LockMutex(gmutex(c->r[0])); c->r[0] = 0; }
IMP(pthread_mutex_unlock) { SDL_UnlockMutex(gmutex(c->r[0])); c->r[0] = 0; }

#define MAX_KEYS 64
static _Thread_local uint32_t tls_values[MAX_KEYS];
static int nkeys;
IMP(pthread_key_create) { SDL_LockMutex(global_lock); st32(c->r[0], (uint32_t)nkeys++); SDL_UnlockMutex(global_lock); c->r[0] = 0; }
IMP(pthread_key_delete) { c->r[0] = 0; }
IMP(pthread_getspecific) { c->r[0] = c->r[0] < MAX_KEYS ? tls_values[c->r[0]] : 0; }
IMP(pthread_setspecific) { if (c->r[0] < MAX_KEYS) tls_values[c->r[0]] = c->r[1]; c->r[0] = 0; }

IMP(pthread_once)
{
    uint32_t once = c->r[0], fn = c->r[1];
    SDL_LockMutex(global_lock);
    int run = ld32(once) == 0;
    if (run) st32(once, 1);
    SDL_UnlockMutex(global_lock);
    if (run) guest_call(c, fn, 0, NULL);
    c->r[0] = 0;
}

typedef struct { uint32_t fn, arg; } ThreadStart;
#ifdef __ANDROID__
static SDL_AtomicInt guest_active;
static bool guest_closing;
bool frog_guest_workers_shutdown(void) {
    SDL_LockMutex(global_lock); guest_closing=true; SDL_UnlockMutex(global_lock);
    Uint64 until=SDL_GetTicks()+750;
    while (SDL_GetAtomicInt(&guest_active)>0 && SDL_GetTicks()<until) SDL_Delay(10);
    return SDL_GetAtomicInt(&guest_active)==0;
}
#endif
static void glFinish_hook(void) { extern void gl_finish(void); gl_finish(); }
static int SDLCALL thread_main(void *p)
{
    ThreadStart ts = *(ThreadStart *)p;
    free(p);
    extern void gl_thread_attach(void);
    gl_thread_attach();
    CPU *c = cpu_current();
    guest_call(c, ts.fn, 1, &ts.arg);
    glFinish_hook();
#ifdef __ANDROID__
    SDL_AddAtomicInt(&guest_active,-1);
#endif
    return 0;
}
static _Thread_local uint32_t self_id;
static uint32_t next_tid = 2;
IMP(pthread_attr_init) { memset(gstr(c->r[0]), 0, 24); c->r[0] = 0; }
IMP(pthread_attr_setdetachstate) { c->r[0] = 0; }
IMP(pthread_create)
{
    ThreadStart *ts = (ThreadStart *)malloc(sizeof *ts);
    ts->fn = c->r[2]; ts->arg = c->r[3];
#ifdef __ANDROID__
    SDL_LockMutex(global_lock);
    if (guest_closing) { SDL_UnlockMutex(global_lock); free(ts); c->r[0]=11; return; }
    SDL_AddAtomicInt(&guest_active,1);
    SDL_UnlockMutex(global_lock);
#endif
    SDL_Thread *t = SDL_CreateThread(thread_main, "guest", ts);
    if (!t) {
#ifdef __ANDROID__
        SDL_AddAtomicInt(&guest_active,-1);
#endif
        free(ts); c->r[0] = 11; return;
    }
    SDL_DetachThread(t);
    SDL_LockMutex(global_lock);
    uint32_t id = next_tid++;
    SDL_UnlockMutex(global_lock);
    if (c->r[0]) st32(c->r[0], id);
    c->r[0] = 0;
}
IMP(pthread_self) { if (!self_id) self_id = (uint32_t)SDL_GetCurrentThreadID() | 0x40000000u; c->r[0] = self_id; }

void libc_init(void) { global_lock = SDL_CreateMutex(); stdio_lock=SDL_CreateMutex(); if(!global_lock||!stdio_lock) fatal("host mutex initialization failed"); }
