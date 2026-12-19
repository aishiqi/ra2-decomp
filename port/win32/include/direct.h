// SPDX-License-Identifier: MIT
// Directory functions (<direct.h>); drive numbers report a single drive, C:.
#pragma once
#include "crt_compat.h"
#include <unistd.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

int ra2_mkdir(const char *path);
int ra2_rmdir(const char *path);
int ra2_chdir(const char *path);
char *ra2_getcwd(char *buf, int size);
int _getdrive(void);
int _chdrive(int drive);
char *_getdcwd(int drive, char *buf, int size);

#define _mkdir(p) ra2_mkdir(p)
#define _rmdir(p) ra2_rmdir(p)
#define _chdir(p) ra2_chdir(p)
#define _getcwd(b, n) ra2_getcwd(b, n)

#ifdef __cplusplus
}
static inline int mkdir(const char *path) { return ra2_mkdir(path); }
#endif
