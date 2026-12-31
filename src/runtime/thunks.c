/* Indirect calls, host thunks and per-thread guest CPUs.
 *
 * Every host function the guest can hold a pointer to (imports through the
 * GOT, JNI table entries, OpenSL ES interface methods) gets a 4-byte slot at
 * THUNK_BASE + 4*i. call_indirect() sends those to the host; everything else
 * goes through the lifter's g_funcs table. */
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>

/* Dispatch table built from the lifter's funcs.inc: F(image offset, thumb, fn),
 * emitted in address order. */
#include "funcs.h"
typedef struct { uint32_t addr; GuestFn fn; } FuncEntry;
static const FuncEntry g_funcs[] = {
#define F(addr, thumb, fn) {IMG_BASE + (addr), fn},
#include "funcs.inc"
#undef F
};
static const uint32_t g_func_count = sizeof g_funcs / sizeof g_funcs[0];

/* Provided by imports.c: the imp_<name> registry. */
typedef struct { const char *name; GuestFn fn; } ImportEntry;
extern const ImportEntry g_imports[];
extern const uint32_t g_import_count;

#define MAX_THUNKS 8192
static struct { const char *name; GuestFn fn; } thunks[MAX_THUNKS];
static uint32_t nthunks;
_Thread_local const char *g_thunk_name; /* name of the thunk being run, for shared handlers */

uint32_t thunk_new(const char *name, GuestFn fn)
{
    if (nthunks == 0) mem_commit(THUNK_BASE, MAX_THUNKS * 4);
    if (nthunks >= MAX_THUNKS) fatal("out of thunk slots");
    thunks[nthunks].name = name;
    thunks[nthunks].fn = fn;
    uint32_t a = THUNK_BASE + 4 * nthunks++;
    st32(a, 0xE12FFF1E); /* "bx lr", so a stray guest read sees code */
    return a;
}

GuestFn import_lookup(const char *name)
{
    for (uint32_t i = 0; i < g_import_count; i++)
        if (!strcmp(g_imports[i].name, name)) return g_imports[i].fn;
    return NULL;
}

static void missing_import(CPU *c)
{
    (void)c;
    /* the name is recovered from the thunk table in call_indirect */
}

uint32_t import_thunk(const char *name)
{
    for (uint32_t i = 0; i < nthunks; i++)
        if (thunks[i].name && !strcmp(thunks[i].name, name)) return THUNK_BASE + 4 * i;
    GuestFn fn = import_lookup(name);
    return thunk_new(name, fn ? fn : missing_import);
}

static const FuncEntry *find_func(uint32_t addr)
{
    uint32_t lo = 0, hi = g_func_count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (g_funcs[mid].addr < addr) lo = mid + 1;
        else hi = mid;
    }
    return lo < g_func_count && g_funcs[lo].addr == addr ? &g_funcs[lo] : NULL;
}

void call_indirect(CPU *c, uint32_t addr)
{
    if (addr >= THUNK_BASE) {
        uint32_t i = (addr - THUNK_BASE) / 4;
        if (i >= nthunks) guest_trap(c, addr, "call into unused thunk slot");
        if (thunks[i].fn == missing_import)
            fatal("guest called unimplemented import %s (lr=%08X)", thunks[i].name, c->r[14]);
        const char *prev = g_thunk_name;
        g_thunk_name = thunks[i].name;
        thunks[i].fn(c);
        g_thunk_name = prev;
        return;
    }
    const FuncEntry *f = find_func(addr & ~1u);
    if (!f) guest_trap(c, addr, "indirect call to an address the lifter did not emit");
    f->fn(c);
}

void guest_trap(CPU *c, uint32_t addr, const char *why)
{
    fprintf(stderr, "\n[froggrav] guest trap at %08X (image +%06X): %s\n", addr, addr - IMG_BASE, why);
    for (int i = 0; i < 16; i += 4)
        fprintf(stderr, "  r%-2d %08X  r%-2d %08X  r%-2d %08X  r%-2d %08X\n",
                i, c->r[i], i + 1, c->r[i + 1], i + 2, c->r[i + 2], i + 3, c->r[i + 3]);
    fflush(stderr);
    abort();
}

uint32_t guest_call(CPU *c, uint32_t addr, int n, const uint32_t *args)
{
    uint32_t saved[16];
    memcpy(saved, c->r, sizeof saved);
    uint32_t sp = c->r[13];
    if (n > 4) {
        sp -= 4u * (uint32_t)(n - 4);
        sp &= ~7u;
        for (int i = 4; i < n; i++) st32(sp + 4u * (uint32_t)(i - 4), args[i]);
    }
    sp &= ~7u;
    c->r[13] = sp;
    for (int i = 0; i < 4 && i < n; i++) c->r[i] = args[i];
    c->r[14] = 0xFFFF0000u; /* return sentinel: generated code returns when it branches to the entry lr */
    call_indirect(c, addr);
    uint32_t r0 = c->r[0];
    memcpy(c->r, saved, sizeof saved);
    return r0;
}

static SDL_TLSID cpu_tls;

CPU *cpu_current(void)
{
    CPU *c = (CPU *)SDL_GetTLS(&cpu_tls);
    if (!c) {
        c = (CPU *)calloc(1, sizeof *c);
        c->r[13] = stack_alloc();
        SDL_SetTLS(&cpu_tls, c, free);
    }
    return c;
}
