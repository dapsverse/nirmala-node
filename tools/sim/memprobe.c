#include "memprobe.h"
size_t pr_cur = 0, pr_max = 0;
void *pr_alloc(size_t n) { void *p = malloc(n); if (p) { pr_cur += malloc_usable_size(p); if (pr_cur > pr_max) pr_max = pr_cur; } return p; }
void pr_free(void *p) { if (p) pr_cur -= malloc_usable_size(p); free(p); }
void *pr_realloc(void *p, size_t n) { if (p) pr_cur -= malloc_usable_size(p); void *q = realloc(p, n); if (q) { pr_cur += malloc_usable_size(q); if (pr_cur > pr_max) pr_max = pr_cur; } else if (p) pr_cur += malloc_usable_size(p); return q; }
