// SPDX-License-Identifier: MIT
// Heap extensions (<malloc.h>) on the macOS allocator.
#pragma once
#include "crt_compat.h"

#ifdef __cplusplus
extern "C" {
#endif

#define _alloca alloca
size_t malloc_size(const void *ptr);
static inline size_t _msize(void *p) { return p ? malloc_size(p) : 0; }
static inline int _heapmin(void) { return 0; }
static inline int _heapchk(void) { return -2; }
#define _HEAPOK (-2)
#define _expand(p, n) ((void *)0)

#ifdef __cplusplus
}
#endif
