// SPDX-License-Identifier: MIT
// Low-level file I/O (<io.h>) on POSIX descriptors, with Windows path resolution.
#pragma once
#include "crt_compat.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif
#ifndef O_TEXT
#define O_TEXT 0
#endif
#ifndef O_RAW
#define O_RAW O_BINARY
#endif
#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_RDWR O_RDWR
#define _O_APPEND O_APPEND
#define _O_CREAT O_CREAT
#define _O_TRUNC O_TRUNC
#define _O_EXCL O_EXCL
#define _O_BINARY O_BINARY
#define _O_TEXT O_TEXT
#define _O_RAW O_BINARY
#define _S_IREAD S_IRUSR
#define _S_IWRITE S_IWUSR
#define _S_IFDIR S_IFDIR
#define _S_IFREG S_IFREG

#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_SUBDIR 0x10
#define _A_ARCH 0x20

struct _finddata_t {
	unsigned attrib;
	time_t time_create;
	time_t time_access;
	time_t time_write;
	uint32_t size;
	char name[260];
};

int ra2_open(const char *path, int flags, ...);
int ra2_access(const char *path, int mode);
int ra2_unlink(const char *path);
int32_t filelength(int fd);
int32_t ra2_tell(int fd);
int ra2_chsize(int fd, int32_t size);
int ra2_setmode(int fd, int mode);
intptr_t _findfirst(const char *spec, struct _finddata_t *data);
int _findnext(intptr_t handle, struct _finddata_t *data);
int _findclose(intptr_t handle);

#define open(...) ra2_open(__VA_ARGS__)
#define _open(...) ra2_open(__VA_ARGS__)
#define _sopen(p, f, s, ...) ra2_open(p, f, ##__VA_ARGS__)
#define sopen _sopen
#define access(p, m) ra2_access(p, m)
#define _access(p, m) ra2_access(p, m)
#define unlink(p) ra2_unlink(p)
#define _unlink(p) ra2_unlink(p)
#define _read read
#define _write write
#define _close close
#define _lseek lseek
#define _filelength filelength
#define tell ra2_tell
#define _tell ra2_tell
#define chsize ra2_chsize
#define _chsize ra2_chsize
#define setmode ra2_setmode
#define _setmode ra2_setmode
#define _commit fsync
#define _dup dup
#define _dup2 dup2
#define eof ra2_eof
#define _eof ra2_eof
int ra2_eof(int fd);

#ifdef __cplusplus
}
#endif
