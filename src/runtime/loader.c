/* Loads libKaeruMain.so (read from the user's APK) into guest memory at
 * IMG_BASE, applies its relocations and binds its imports to host thunks.
 * The generated code is the .so's .text; this places the .so's data where
 * that code expects it. */
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>

#define PT_LOAD 1
#define PT_DYNAMIC 2
#define DT_NULL 0
#define DT_STRTAB 5
#define DT_SYMTAB 6
#define DT_REL 17
#define DT_RELSZ 18
#define DT_JMPREL 23
#define DT_PLTRELSZ 2
#define DT_INIT_ARRAY 25
#define DT_INIT_ARRAYSZ 27
#define DT_HASH 4

#define R_ARM_ABS32 2
#define R_ARM_GLOB_DAT 21
#define R_ARM_JUMP_SLOT 22
#define R_ARM_RELATIVE 23

static uint32_t dyn_symtab, dyn_strtab, dyn_nsyms, init_array, init_count;

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

/* Data objects the .so imports. Everything else imported is a function. */
static uint32_t sF, guard;
uint32_t loader_sF(void) { return sF; }

static uint32_t data_import(const char *name)
{
    if (!strcmp(name, "__sF")) {
        /* bionic's FILE is 84 bytes; stdin, stdout, stderr. The libc shims
         * recognise these three addresses. */
        if (!sF) sF = galloc_static(84 * 3);
        return sF;
    }
    if (!strcmp(name, "__stack_chk_guard")) {
        if (!guard) { guard = galloc_static(4); st32(guard, 0xC0FFEE00u); }
        return guard;
    }
    if (!strncmp(name, "SL_IID_", 7)) {
        /* const SLInterfaceID SL_IID_X: a variable holding a pointer to a
         * 16-byte id. The OpenSL ES shim compares the pointed-to address. */
        extern uint32_t sles_iid(const char *name);
        return sles_iid(name);
    }
    return 0;
}

static uint32_t resolve(uint32_t symidx)
{
    uint32_t s = IMG_BASE + dyn_symtab + symidx * 16;
    uint32_t value = ld32(s + 4);
    uint16_t shndx = ld16(s + 14);
    const char *name = gstr(IMG_BASE + dyn_strtab + ld32(s));
    if (shndx != 0) return IMG_BASE + value; /* defined here (keeps the Thumb bit) */
    uint32_t d = data_import(name);
    if (d) return d;
    return import_thunk(name);
}

static void apply_rel(uint32_t rel, uint32_t size)
{
    for (uint32_t r = rel; r < rel + size; r += 8) {
        uint32_t off = ld32(IMG_BASE + r), info = ld32(IMG_BASE + r + 4);
        uint32_t P = IMG_BASE + off, type = info & 0xFF, sym = info >> 8;
        switch (type) {
        case R_ARM_RELATIVE: st32(P, ld32(P) + IMG_BASE); break;
        case R_ARM_ABS32: st32(P, ld32(P) + resolve(sym)); break;
        case R_ARM_GLOB_DAT:
        case R_ARM_JUMP_SLOT: st32(P, resolve(sym)); break;
        default: fatal("unhandled relocation type %u at %08X", type, off);
        }
    }
}

void image_load(const uint8_t *so, size_t len)
{
    if (len < 52 || memcmp(so, "\x7f" "ELF\x01\x01", 6) || rd16(so + 18) != 40)
        fatal("libKaeruMain.so is not a 32-bit ARM ELF");
    uint32_t phoff = rd32(so + 28);
    uint16_t phnum = rd16(so + 44);
    uint32_t dyn = 0, top = 0;
    for (int i = 0; i < phnum; i++) {
        const uint8_t *ph = so + phoff + 32 * i;
        uint32_t type = rd32(ph), off = rd32(ph + 4), va = rd32(ph + 8), fsz = rd32(ph + 16), msz = rd32(ph + 20);
        if (type == PT_LOAD) {
            if (off + fsz > len) fatal("truncated libKaeruMain.so");
            mem_commit(IMG_BASE + va, msz);
            memcpy(g_mem + IMG_BASE + va, so + off, fsz);
            if (va + msz > top) top = va + msz;
        } else if (type == PT_DYNAMIC) {
            dyn = va;
        }
    }
    if (!dyn) fatal("libKaeruMain.so has no dynamic segment");

    uint32_t rel = 0, relsz = 0, jmprel = 0, pltrelsz = 0, hash = 0;
    for (uint32_t d = IMG_BASE + dyn;; d += 8) {
        uint32_t tag = ld32(d), val = ld32(d + 4);
        if (tag == DT_NULL) break;
        switch (tag) {
        case DT_STRTAB: dyn_strtab = val; break;
        case DT_SYMTAB: dyn_symtab = val; break;
        case DT_HASH: hash = val; break;
        case DT_REL: rel = val; break;
        case DT_RELSZ: relsz = val; break;
        case DT_JMPREL: jmprel = val; break;
        case DT_PLTRELSZ: pltrelsz = val; break;
        case DT_INIT_ARRAY: init_array = val; break;
        case DT_INIT_ARRAYSZ: init_count = val / 4; break;
        }
    }
    dyn_nsyms = hash ? ld32(IMG_BASE + hash + 4) : 0; /* nchain = number of symbols */
    apply_rel(rel, relsz);
    apply_rel(jmprel, pltrelsz);
    LOG("image: %u KB at %08X, %u symbols, %u init functions", top / 1024, IMG_BASE, dyn_nsyms, init_count);
}

uint32_t image_symbol(const char *name)
{
    for (uint32_t i = 1; i < dyn_nsyms; i++) {
        uint32_t s = IMG_BASE + dyn_symtab + i * 16;
        if (ld16(s + 14) && !strcmp(gstr(IMG_BASE + dyn_strtab + ld32(s)), name))
            return IMG_BASE + ld32(s + 4);
    }
    return 0;
}

void image_run_init(CPU *c)
{
    /* init_array entries were relocated with R_ARM_RELATIVE above */
    for (uint32_t i = 0; i < init_count; i++) {
        uint32_t fn = ld32(IMG_BASE + init_array + 4 * i);
        if (fn && fn != 0xFFFFFFFFu) guest_call(c, fn, 0, NULL);
    }
}
