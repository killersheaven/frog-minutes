/* Host replacements for guest functions listed in tools/overrides.txt:
 * libgcc's EABI integer division and soft-float helpers (exact IEEE results
 * on the host FPU are what the original soft-float code computes), plus the
 * C++ throw entry, which cannot unwind lifted frames. */
#include "runtime.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define OVR(name) void ovr_##name(CPU *c)

static inline float F(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static inline double D(uint32_t lo, uint32_t hi) { uint64_t v = (uint64_t)hi << 32 | lo; double d; memcpy(&d, &v, 8); return d; }
#define A_D D(c->r[0], c->r[1])
#define B_D D(c->r[2], c->r[3])
#define A_F F(c->r[0])
#define B_F F(c->r[1])

static int32_t d2i(double d) { if (d != d) return 0; if (d >= 2147483647.0) return INT32_MAX; if (d <= -2147483648.0) return INT32_MIN; return (int32_t)d; }
static uint32_t d2u(double d) { if (!(d > 0)) return 0; if (d >= 4294967295.0) return UINT32_MAX; return (uint32_t)d; }

/* integer division; divide by zero returns 0 as libgcc's __aeabi_idiv0 does */
OVR(__aeabi_uidiv) { uint32_t b = c->r[1]; c->r[0] = b ? c->r[0] / b : 0; }
OVR(__aeabi_uidivmod) { uint32_t a = c->r[0], b = c->r[1]; c->r[0] = b ? a / b : 0; c->r[1] = b ? a % b : 0; }
OVR(__aeabi_idiv)
{
    int32_t a = (int32_t)c->r[0], b = (int32_t)c->r[1];
    c->r[0] = !b ? 0 : (a == INT32_MIN && b == -1) ? (uint32_t)a : (uint32_t)(a / b);
}
OVR(__aeabi_idivmod)
{
    int32_t a = (int32_t)c->r[0], b = (int32_t)c->r[1];
    if (!b) { c->r[0] = 0; c->r[1] = 0; return; }
    if (a == INT32_MIN && b == -1) { c->r[0] = (uint32_t)a; c->r[1] = 0; return; }
    c->r[0] = (uint32_t)(a / b); c->r[1] = (uint32_t)(a % b);
}

/* double */
OVR(__aeabi_dadd) { retd(c, A_D + B_D); }
OVR(__aeabi_dsub) { retd(c, A_D - B_D); }
OVR(__aeabi_drsub) { retd(c, B_D - A_D); }
OVR(__aeabi_dmul) { retd(c, A_D * B_D); }
OVR(__aeabi_ddiv) { retd(c, A_D / B_D); }
OVR(__aeabi_dcmpeq) { c->r[0] = A_D == B_D; }
OVR(__aeabi_dcmplt) { c->r[0] = A_D < B_D; }
OVR(__aeabi_dcmple) { c->r[0] = A_D <= B_D; }
OVR(__aeabi_dcmpge) { c->r[0] = A_D >= B_D; }
OVR(__aeabi_dcmpgt) { c->r[0] = A_D > B_D; }
OVR(__aeabi_d2iz) { c->r[0] = (uint32_t)d2i(A_D); }
OVR(__aeabi_d2uiz) { c->r[0] = d2u(A_D); }
OVR(__aeabi_d2f) { retf(c, (float)A_D); }
OVR(__aeabi_f2d) { retd(c, (double)A_F); }
OVR(__aeabi_i2d) { retd(c, (double)(int32_t)c->r[0]); }
OVR(__aeabi_ui2d) { retd(c, (double)c->r[0]); }

/* float */
OVR(__aeabi_fadd) { retf(c, A_F + B_F); }
OVR(__aeabi_fsub) { retf(c, A_F - B_F); }
OVR(__aeabi_frsub) { retf(c, B_F - A_F); }
OVR(__aeabi_fmul) { retf(c, A_F * B_F); }
OVR(__aeabi_fdiv) { retf(c, A_F / B_F); }
OVR(__aeabi_fcmpeq) { c->r[0] = A_F == B_F; }
OVR(__aeabi_fcmplt) { c->r[0] = A_F < B_F; }
OVR(__aeabi_fcmple) { c->r[0] = A_F <= B_F; }
OVR(__aeabi_fcmpge) { c->r[0] = A_F >= B_F; }
OVR(__aeabi_fcmpgt) { c->r[0] = A_F > B_F; }
OVR(__aeabi_f2iz) { c->r[0] = (uint32_t)d2i(A_F); }
OVR(__aeabi_f2uiz) { c->r[0] = d2u(A_F); }
OVR(__aeabi_i2f) { retf(c, (float)(int32_t)c->r[0]); }
OVR(__aeabi_ui2f) { retf(c, (float)c->r[0]); }

/* libgcc comparisons: -1, 0, 1; unordered returns 1 */
OVR(__cmpdf2) { double a = A_D, b = B_D; c->r[0] = a < b ? (uint32_t)-1 : a == b ? 0 : 1; }
OVR(__cmpsf2) { float a = A_F, b = B_F; c->r[0] = a < b ? (uint32_t)-1 : a == b ? 0 : 1; }

/* 64-bit integer to float */
static inline uint64_t U64(CPU *c) { return (uint64_t)c->r[1] << 32 | c->r[0]; }
OVR(__floatundidf) { retd(c, (double)U64(c)); }
OVR(__floatdidf) { retd(c, (double)(int64_t)U64(c)); }
OVR(__floatundisf) { retf(c, (float)U64(c)); }
OVR(__floatdisf) { retf(c, (float)(int64_t)U64(c)); }

OVR(__cxa_throw)
{
    fatal("guest threw a C++ exception (object %08X, type %08X); lifted code cannot unwind", c->r[0], c->r[1]);
}
