/* Shared declarations for the Frog Minutes host runtime (src/runtime/).
 * cpu.h is the contract with the generated code; this header is runtime-only. */
#pragma once
#include "cpu.h"
#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ---- util ---- */
_Noreturn void fatal(const char *fmt, ...);
void logf_(const char *fmt, ...);
#define LOG(...) logf_(__VA_ARGS__)

/* ---- mem.c ---- */
void mem_reserve(void);
void mem_commit(uint32_t addr, uint32_t size);
void heap_init(void);
uint32_t gmalloc(uint32_t n);
void gfree(uint32_t p);
uint32_t grealloc(uint32_t p, uint32_t n);
uint32_t gmalloc_usable(uint32_t p);
uint32_t galloc_static(uint32_t n);
uint32_t gstrdup_static(const char *s);
uint32_t stack_alloc(void);

static inline char *gstr(uint32_t a) { return (char *)(g_mem + a); }

/* ---- argument helpers (AAPCS, soft-float) ---- */
static inline uint32_t arg(CPU *c, int i) { return i < 4 ? c->r[i] : ld32(c->r[13] + 4u * (uint32_t)(i - 4)); }
static inline float argf(CPU *c, int i) { uint32_t v = arg(c, i); float f; memcpy(&f, &v, 4); return f; }
static inline double argd(CPU *c, int i) /* i must be even for a register pair */
{
    uint64_t v = (uint64_t)arg(c, i) | ((uint64_t)arg(c, i + 1) << 32);
    double d; memcpy(&d, &v, 8); return d;
}
static inline void retf(CPU *c, float f) { memcpy(&c->r[0], &f, 4); }
static inline void retd(CPU *c, double d) { uint64_t v; memcpy(&v, &d, 8); c->r[0] = (uint32_t)v; c->r[1] = (uint32_t)(v >> 32); }
static inline void ret64(CPU *c, uint64_t v) { c->r[0] = (uint32_t)v; c->r[1] = (uint32_t)(v >> 32); }

/* ---- thunks.c: host functions with guest addresses ---- */
#define THUNK_BASE 0xF0000000u
extern _Thread_local const char *g_thunk_name;
uint32_t thunk_new(const char *name, GuestFn fn);   /* returns its guest address */
GuestFn import_lookup(const char *name);             /* imp_<name> or NULL */
uint32_t import_thunk(const char *name);             /* thunk for an import, trapping stub if unknown */
/* Call guest function at addr with up to 4 args on a CPU that already has a stack. */
uint32_t guest_call(CPU *c, uint32_t addr, int n, const uint32_t *args);
CPU *cpu_current(void);                              /* per-host-thread guest CPU */

/* ---- loader.c ---- */
typedef struct {
    uint32_t init_array, init_count;
} ImageInfo;
void image_load(const uint8_t *so, size_t len);
uint32_t image_symbol(const char *name); /* guest address incl. Thumb bit, 0 if absent */
void image_run_init(CPU *c);

/* ---- apk.c ---- */
int apk_open(const char *path);
/* Read a whole entry; returns malloc'd host buffer or NULL. name is relative to the zip root. */
uint8_t *apk_read(const char *name, size_t *len);
int apk_exists(const char *name);
int inflate_raw(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen); /* 0 ok */

/* ---- png.c ---- */
/* Decode to RGBA8; returns malloc'd pixels or NULL. */
uint8_t *png_decode(const uint8_t *data, size_t len, int *w, int *h);

/* ---- jni.c ---- */
uint32_t jni_env(void);       /* guest JNIEnv* */
uint32_t jni_vm(void);        /* guest JavaVM* */
uint32_t jni_new_object(const char *cls);
uint32_t jni_new_string(const char *s);
void jni_init(void);

/* ---- gl.c ---- */
void gl_init(void);

/* ---- host state ---- */
extern int g_screen_w, g_screen_h;
extern const char *g_lang; /* "en" or "ja" */
