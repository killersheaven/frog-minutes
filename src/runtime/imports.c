/* Registry of the .so's imported functions, by name, from the lifter's
 * imports.inc. Lets the loader point GOT entries (function pointers the guest
 * passes around) at host thunks for the same imp_<name> the lifted code calls
 * directly. IMPD entries are data and are bound by loader.c. */
#include "runtime.h"
#include "funcs.h"

typedef struct { const char *name; GuestFn fn; } ImportEntry;

const ImportEntry g_imports[] = {
#define IMPF(n) {#n, imp_##n},
#define IMPD(n)
#include "imports.inc"
#undef IMPF
#undef IMPD
};
const uint32_t g_import_count = sizeof g_imports / sizeof g_imports[0];
