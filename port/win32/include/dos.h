// SPDX-License-Identifier: MIT
// DOS compatibility (<dos.h>): drive queries and file attributes.
#pragma once
#include "crt_compat.h"
#include "direct.h"

#ifdef __cplusplus
extern "C" {
#endif

#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_VOLID 0x08
#define _A_SUBDIR 0x10
#define _A_ARCH 0x20

struct _diskfree_t {
	unsigned total_clusters;
	unsigned avail_clusters;
	unsigned sectors_per_cluster;
	unsigned bytes_per_sector;
};
#define diskfree_t _diskfree_t

void _dos_getdrive(unsigned *drive);
void _dos_setdrive(unsigned drive, unsigned *count);
unsigned _dos_getdiskfree(unsigned drive, struct _diskfree_t *info);
static inline void _disable(void) {}
static inline void _enable(void) {}

#ifdef __cplusplus
}
#endif
