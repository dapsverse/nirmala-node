// Memory probe for the simulator (see MEMPROBE in sim_main.cpp): LVGL's allocator counts what it hands out.
#pragma once
#include <stdlib.h>
#include <malloc.h>
#ifdef __cplusplus
extern "C" {
#endif
extern size_t pr_cur, pr_max;
void *pr_alloc(size_t n);
void pr_free(void *p);
void *pr_realloc(void *p, size_t n);
#ifdef __cplusplus
}
#endif
