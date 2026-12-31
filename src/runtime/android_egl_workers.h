#pragma once
#include <stdbool.h>
bool frog_egl_workers_init(void);
bool frog_egl_workers_attach(void);
void frog_egl_workers_detach(void);
bool frog_egl_workers_shutdown(void);
