/* Guest address space and guest heap.
 *
 * The full 4 GB guest space is reserved up front so any guest u32 maps to
 * g_mem + a. Regions are committed on demand. Page 0 stays uncommitted so a
 * guest null dereference faults on the host and is reported by the handler in
 * main.c.
 *
 * Layout (guest addresses):
 *   0x10000000  libKaeruMain.so image (IMG_BASE), see loader.c
 *   0x20000000  guest heap (HEAP_SIZE), boundary-tag first-fit allocator
 *   0x60000000  guest stacks, STACK_SIZE each
 *   0x70000000  host-owned guest data: JNI tables, SL objects, strings (bump)
 *   0xF0000000  host thunks, 4 bytes per entry, see thunks.c
 */
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif

uint8_t *g_mem;

void mem_reserve(void)
{
#ifdef _WIN32
    g_mem = (uint8_t *)VirtualAlloc(NULL, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS);
#else
    g_mem = (uint8_t *)mmap(NULL, 0x100000000ull, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (g_mem == MAP_FAILED) g_mem = NULL;
#endif
    if (!g_mem) fatal("could not reserve the 4 GB guest address space");
}

void mem_commit(uint32_t addr, uint32_t size)
{
    uint32_t lo = addr & ~0xFFFu;
    uint64_t hi = ((uint64_t)addr + size + 0xFFF) & ~0xFFFull;
#ifdef _WIN32
    if (!VirtualAlloc(g_mem + lo, (SIZE_T)(hi - lo), MEM_COMMIT, PAGE_READWRITE))
        fatal("commit failed at %08X (+%X)", addr, size);
#else
    if (mprotect(g_mem + lo, (size_t)(hi - lo), PROT_READ | PROT_WRITE))
        fatal("commit failed at %08X (+%X)", addr, size);
#endif
}

/* ---- guest heap -------------------------------------------------------
 * Block header (8 bytes, guest memory): size|used flag, previous block size.
 * Payloads are 8-aligned, as the ARM EABI expects of malloc.
 */
#define HEAP_BASE 0x20000000u
#define HEAP_SIZE 0x20000000u /* 512 MB, committed lazily below */
#define HDR 8u

static uint32_t heap_top;      /* end of the committed, formatted heap */
static uint32_t heap_rover;    /* where the next search starts */
static SDL_Mutex *heap_lock;

static inline uint32_t bsize(uint32_t b) { return ld32(b) & ~7u; }
static inline int bused(uint32_t b) { return ld32(b) & 1; }
static inline void bset(uint32_t b, uint32_t size, int used) { st32(b, size | (used ? 1u : 0u)); }

void heap_init(void)
{
    heap_lock = SDL_CreateMutex();
    mem_commit(HEAP_BASE, 0x01000000);
    heap_top = HEAP_BASE + 0x01000000;
    /* one free block spanning the committed area, then a used sentinel */
    bset(HEAP_BASE, heap_top - HEAP_BASE - HDR, 0);
    st32(HEAP_BASE + 4, 0);
    bset(heap_top - HDR, 0, 1);
    st32(heap_top - HDR + 4, heap_top - HEAP_BASE - HDR);
    heap_rover = HEAP_BASE;
}

static void heap_grow(uint32_t need)
{
    uint32_t grow = (need + 0x00FFFFFF) & ~0x00FFFFFFu;
    if (heap_top + grow > HEAP_BASE + HEAP_SIZE) fatal("guest heap exhausted (%u bytes asked)", need);
    uint32_t old_sentinel = heap_top - HDR;
    mem_commit(heap_top, grow);
    heap_top += grow;
    /* old sentinel becomes a free block covering the new area */
    uint32_t prev = ld32(old_sentinel + 4);
    bset(old_sentinel, heap_top - HDR - old_sentinel, 0);
    st32(old_sentinel + 4, prev);
    bset(heap_top - HDR, 0, 1);
    st32(heap_top - HDR + 4, heap_top - HDR - old_sentinel);
    /* merge with the block before it if that is free */
    uint32_t pb = old_sentinel - prev;
    if (prev && !bused(pb)) {
        uint32_t ns = bsize(pb) + bsize(old_sentinel);
        bset(pb, ns, 0);
        st32(heap_top - HDR + 4, heap_top - HDR - pb);
    }
}

static uint32_t heap_alloc_locked(uint32_t n)
{
    uint32_t need = (n + HDR + 7) & ~7u;
    if (need < 16) need = 16;
    for (int pass = 0; pass < 3; pass++) {
        uint32_t start = pass == 0 ? heap_rover : HEAP_BASE;
        for (uint32_t b = start; b < heap_top - HDR; b += bsize(b)) {
            if (bused(b) || bsize(b) < need) continue;
            uint32_t sz = bsize(b);
            if (sz - need >= 32) { /* split */
                uint32_t rest = b + need;
                bset(rest, sz - need, 0);
                st32(rest + 4, need);
                st32(b + sz + 4, sz - need);
                sz = need;
            }
            bset(b, sz, 1);
            heap_rover = b;
            return b + HDR;
        }
        if (pass == 1) heap_grow(need);
    }
    fatal("guest malloc(%u) failed", n);
    return 0;
}

uint32_t gmalloc(uint32_t n)
{
    SDL_LockMutex(heap_lock);
    uint32_t p = heap_alloc_locked(n);
    SDL_UnlockMutex(heap_lock);
    return p;
}

void gfree(uint32_t p)
{
    if (!p) return;
    SDL_LockMutex(heap_lock);
    uint32_t b = p - HDR;
    if (b < HEAP_BASE || b >= heap_top || !bused(b)) fatal("guest free of bad pointer %08X", p);
    uint32_t sz = bsize(b);
    uint32_t next = b + sz;
    if (!bused(next)) { /* merge forward */
        sz += bsize(next);
    }
    uint32_t prev = ld32(b + 4);
    if (prev && !bused(b - prev)) { /* merge backward */
        b -= prev;
        sz += bsize(b);
    }
    bset(b, sz, 0);
    st32(b + sz + 4, sz);
    if (heap_rover > b && heap_rover < b + sz) heap_rover = b;
    SDL_UnlockMutex(heap_lock);
}

uint32_t gmalloc_usable(uint32_t p) { return bsize(p - HDR) - HDR; }

uint32_t grealloc(uint32_t p, uint32_t n)
{
    if (!p) return gmalloc(n);
    if (!n) { gfree(p); return 0; }
    uint32_t have = gmalloc_usable(p);
    if (have >= n) return p;
    uint32_t q = gmalloc(n);
    memcpy(g_mem + q, g_mem + p, have);
    gfree(p);
    return q;
}

/* ---- host-owned guest data (never freed) ------------------------------ */
#define HDATA_BASE 0x70000000u
#define HDATA_SIZE 0x08000000u
static uint32_t hdata_top = HDATA_BASE, hdata_committed = HDATA_BASE;

uint32_t galloc_static(uint32_t n)
{
    static SDL_Mutex *lock;
    if (!lock) lock = SDL_CreateMutex();
    SDL_LockMutex(lock);
    uint32_t p = (hdata_top + 7) & ~7u;
    hdata_top = p + n;
    if (hdata_top > HDATA_BASE + HDATA_SIZE) fatal("host data area full");
    if (hdata_top > hdata_committed) {
        uint32_t grow = (hdata_top - hdata_committed + 0xFFFF) & ~0xFFFFu;
        mem_commit(hdata_committed, grow);
        hdata_committed += grow;
    }
    SDL_UnlockMutex(lock);
    memset(g_mem + p, 0, n);
    return p;
}

uint32_t gstrdup_static(const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1;
    uint32_t p = galloc_static(n);
    memcpy(g_mem + p, s, n);
    return p;
}

/* ---- guest stacks ----------------------------------------------------- */
#define STACK_BASE 0x60000000u
#define STACK_SIZE 0x00200000u /* 2 MB, with an uncommitted guard page below */

uint32_t stack_alloc(void)
{
    static int next;
    static SDL_Mutex *lock;
    if (!lock) lock = SDL_CreateMutex();
    SDL_LockMutex(lock);
    int i = next++;
    SDL_UnlockMutex(lock);
    if (i >= 64) fatal("too many guest threads");
    uint32_t lo = STACK_BASE + (uint32_t)i * (STACK_SIZE + 0x10000) + 0x10000;
    mem_commit(lo, STACK_SIZE);
    return lo + STACK_SIZE; /* full-descending: sp starts at the top */
}
