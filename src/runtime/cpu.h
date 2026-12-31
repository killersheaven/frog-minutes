/* Guest CPU state and memory access shared by generated code and the runtime.
 * Guest: ARMv5TE (ARM + Thumb-1), soft-float, 32-bit address space.
 * Host address of guest address a is g_mem + a (g_mem reserves the full 4 GB). */
#pragma once
#include <stdint.h>
#include <string.h>

#define IMG_BASE 0x10000000u /* libKaeruMain.so vaddr 0 is loaded here */

typedef struct CPU {
    uint32_t r[16]; /* r13 = sp, r14 = lr, r15 unused by generated code */
} CPU;

extern uint8_t *g_mem;

static inline void *gptr(uint32_t a) { return g_mem + a; }

static inline uint8_t  ld8(uint32_t a)  { return g_mem[a]; }
static inline uint16_t ld16(uint32_t a) { uint16_t v; memcpy(&v, g_mem + a, 2); return v; }
static inline uint32_t ld32(uint32_t a) { uint32_t v; memcpy(&v, g_mem + a, 4); return v; }
static inline void st8(uint32_t a, uint8_t v)   { g_mem[a] = v; }
static inline void st16(uint32_t a, uint16_t v) { memcpy(g_mem + a, &v, 2); }
static inline void st32(uint32_t a, uint32_t v) { memcpy(g_mem + a, &v, 4); }

/* Call guest code (or an import thunk) at addr; bit 0 = Thumb, ignored for lookup. */
void call_indirect(CPU *c, uint32_t addr);
/* Unrecoverable lifter gap: undecodable instruction or unknown indirect target. */
void guest_trap(CPU *c, uint32_t addr, const char *why);

typedef void (*GuestFn)(CPU *);
