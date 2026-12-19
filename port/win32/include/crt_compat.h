// SPDX-License-Identifier: MIT
// The Microsoft C runtime extensions the game calls, on top of the macOS C library.
#pragma once

/* Without __GNUC__ the SDK types va_list as void *; claim clang's builtin one first. */
#include <stdarg.h>
#ifndef _VA_LIST_T
#define _VA_LIST_T
#endif
/* Built with wchar_t as a keyword off, wchar_t is unsigned short as under VC6. */
#if defined(__cplusplus) && !defined(_NATIVE_WCHAR_T_DEFINED) && !defined(RA2_WCHAR_T_TYPEDEF)
#define RA2_WCHAR_T_TYPEDEF
typedef unsigned short wchar_t;
#endif
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <limits.h>
#include <float.h>
#include <fenv.h>
#include <alloca.h>
#include <wchar.h>
#include <wctype.h>
#ifdef __cplusplus
#include <cwchar>
#include <cwctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define _MAX_PATH 260
#define _MAX_DRIVE 3
#define _MAX_DIR 256
#define _MAX_FNAME 256
#define _MAX_EXT 256

#ifndef __min
#define __min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef __max
#define __max(a, b) (((a) > (b)) ? (a) : (b))
#endif

/* Path resolution shared by every file API: '\\' becomes '/', a drive prefix ("C:") is dropped
   and each component is matched case-insensitively against what exists on disk. */
char *ra2_resolve_path(const char *path, char *out, size_t size);
/* Splits a search spec such as "C:\\dir\\*.ini" into its directory and last-component pattern. */
void ra2_split_find_spec(const char *spec, char *dir, size_t dsize, char *pattern, size_t psize);

/* Narrow string extensions. */
static inline int ra2_stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
static inline int ra2_strnicmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }
#define stricmp ra2_stricmp
#define _stricmp ra2_stricmp
#define strcmpi ra2_stricmp
#define _strcmpi ra2_stricmp
#define strnicmp ra2_strnicmp
#define _strnicmp ra2_strnicmp
#define memicmp ra2_memicmp
#define _memicmp ra2_memicmp
int ra2_memicmp(const void *a, const void *b, size_t n);
char *strupr(char *s);
char *strlwr(char *s);
char *strrev(char *s);
char *strset(char *s, int c);
char *strnset(char *s, int c, size_t n);
#define _strupr strupr
#define _strlwr strlwr
#define _strrev strrev
#define _strset strset
#define _strnset strnset
#define _strdup strdup
char *itoa(int value, char *buf, int radix);
char *ltoa(long value, char *buf, int radix);
char *ultoa(unsigned long value, char *buf, int radix);
char *_i64toa(long long value, char *buf, int radix);
char *_ui64toa(unsigned long long value, char *buf, int radix);
long long _atoi64(const char *s);
#define _itoa itoa
#define _ltoa ltoa
#define _ultoa ultoa
/* The printf family formats as the Microsoft runtime does (l is 32-bit, I64, %S). */
int ra2_sprintf(char *buf, const char *fmt, ...);
int ra2_vsprintf(char *buf, const char *fmt, va_list args);
int ra2_snprintf(char *buf, size_t count, const char *fmt, ...);
int ra2_vsnprintf(char *buf, size_t count, const char *fmt, va_list args);
int ra2_snprintf_ms(char *buf, size_t count, const char *fmt, ...);
int ra2_vsnprintf_ms(char *buf, size_t count, const char *fmt, va_list args);
int ra2_printf(const char *fmt, ...);
int ra2_vprintf(const char *fmt, va_list args);
int ra2_fprintf(FILE *f, const char *fmt, ...);
int ra2_vfprintf(FILE *f, const char *fmt, va_list args);
#define sprintf(...) ra2_sprintf(__VA_ARGS__)
#define vsprintf(...) ra2_vsprintf(__VA_ARGS__)
#define snprintf(...) ra2_snprintf(__VA_ARGS__)
#define vsnprintf(...) ra2_vsnprintf(__VA_ARGS__)
#define printf(...) ra2_printf(__VA_ARGS__)
#define vprintf(...) ra2_vprintf(__VA_ARGS__)
#define fprintf(...) ra2_fprintf(__VA_ARGS__)
#define vfprintf(...) ra2_vfprintf(__VA_ARGS__)
#define _snprintf ra2_snprintf_ms
#define _vsnprintf ra2_vsnprintf_ms
#define _fileno fileno
#define _fdopen fdopen
#define _tzset tzset
#define _getpid getpid
#define _isatty isatty
char *ecvt(double v, int ndigit, int *decpt, int *sign);
char *fcvt(double v, int ndigit, int *decpt, int *sign);
char *gcvt(double v, int ndigit, char *buf);
#define _ecvt ecvt
#define _fcvt fcvt
#define _gcvt gcvt

/* _rotl, _rotr, _lrotl and _lrotr are compiler builtins under -fms-extensions. */

void _splitpath(const char *path, char *drive, char *dir, char *fname, char *ext);
void _makepath(char *path, const char *drive, const char *dir, const char *fname, const char *ext);
char *_fullpath(char *abs, const char *rel, size_t size);

/* fopen resolves the Windows-style path first. */
FILE *ra2_fopen(const char *path, const char *mode);
FILE *ra2_fsopen(const char *path, const char *mode, int share);
#define fopen(p, m) ra2_fopen(p, m)
#define _fsopen ra2_fsopen

/* Floating-point control word. */
#define _MCW_EM 0x0008001F
#define _MCW_IC 0x00040000
#define _MCW_RC 0x00000300
#define _MCW_PC 0x00030000
#define _RC_NEAR 0x00000000
#define _RC_DOWN 0x00000100
#define _RC_UP 0x00000200
#define _RC_CHOP 0x00000300
#define _PC_24 0x00020000
#define _PC_53 0x00010000
#define _PC_64 0x00000000
#define _EM_INVALID 0x00000010
#define _EM_DENORMAL 0x00080000
#define _EM_ZERODIVIDE 0x00000008
#define _EM_OVERFLOW 0x00000004
#define _EM_UNDERFLOW 0x00000002
#define _EM_INEXACT 0x00000001
#define MCW_EM _MCW_EM
#define MCW_RC _MCW_RC
#define MCW_PC _MCW_PC
#define RC_NEAR _RC_NEAR
#define RC_DOWN _RC_DOWN
#define RC_UP _RC_UP
#define RC_CHOP _RC_CHOP
#define PC_24 _PC_24
#define PC_53 _PC_53
#define PC_64 _PC_64
unsigned int _controlfp(unsigned int value, unsigned int mask);
unsigned int _control87(unsigned int value, unsigned int mask);
unsigned int _clearfp(void);
unsigned int _clear87(void);
unsigned int _statusfp(void);
void _fpreset(void);
int _isnan(double v);
int _finite(double v);
double _copysign(double a, double b);
double _hypot(double a, double b);

/* Wide strings: the build's wchar_t is 16-bit, so these replace the 32-bit macOS ones. */
size_t ra2_wcslen(const wchar_t *s);
wchar_t *ra2_wcscpy(wchar_t *d, const wchar_t *s);
wchar_t *ra2_wcsncpy(wchar_t *d, const wchar_t *s, size_t n);
wchar_t *ra2_wcscat(wchar_t *d, const wchar_t *s);
wchar_t *ra2_wcsncat(wchar_t *d, const wchar_t *s, size_t n);
int ra2_wcscmp(const wchar_t *a, const wchar_t *b);
int ra2_wcsncmp(const wchar_t *a, const wchar_t *b, size_t n);
int ra2_wcsicmp(const wchar_t *a, const wchar_t *b);
int ra2_wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n);
int ra2_wcscoll(const wchar_t *a, const wchar_t *b);
wchar_t *ra2_wcschr(const wchar_t *s, wchar_t c);
wchar_t *ra2_wcsrchr(const wchar_t *s, wchar_t c);
wchar_t *ra2_wcsstr(const wchar_t *s, const wchar_t *sub);
wchar_t *ra2_wcspbrk(const wchar_t *s, const wchar_t *set);
size_t ra2_wcscspn(const wchar_t *s, const wchar_t *set);
size_t ra2_wcsspn(const wchar_t *s, const wchar_t *set);
wchar_t *ra2_wcstok(wchar_t *s, const wchar_t *delim);
wchar_t *ra2_wcsupr(wchar_t *s);
wchar_t *ra2_wcslwr(wchar_t *s);
wchar_t *ra2_wcsdup(const wchar_t *s);
wchar_t *ra2_wcsrev(wchar_t *s);
wchar_t *ra2_wcsset(wchar_t *s, wchar_t c);
long ra2_wcstol(const wchar_t *s, wchar_t **end, int base);
unsigned long ra2_wcstoul(const wchar_t *s, wchar_t **end, int base);
double ra2_wcstod(const wchar_t *s, wchar_t **end);
int ra2_wtoi(const wchar_t *s);
long ra2_wtol(const wchar_t *s);
double ra2_wtof(const wchar_t *s);
wchar_t *ra2_itow(int value, wchar_t *buf, int radix);
wchar_t *ra2_ltow(long value, wchar_t *buf, int radix);
wchar_t *ra2_ultow(unsigned long value, wchar_t *buf, int radix);
int ra2_swprintf(wchar_t *buf, const wchar_t *fmt, ...);
int ra2_vswprintf(wchar_t *buf, const wchar_t *fmt, va_list args);
int ra2_snwprintf(wchar_t *buf, size_t count, const wchar_t *fmt, ...);
int ra2_vsnwprintf(wchar_t *buf, size_t count, const wchar_t *fmt, va_list args);
int ra2_wprintf(const wchar_t *fmt, ...);
int ra2_fwprintf(FILE *f, const wchar_t *fmt, ...);
int ra2_swscanf(const wchar_t *buf, const wchar_t *fmt, ...);
size_t ra2_wcstombs(char *d, const wchar_t *s, size_t n);
size_t ra2_mbstowcs(wchar_t *d, const char *s, size_t n);
int ra2_mbtowc(wchar_t *d, const char *s, size_t n);
int ra2_wctomb(char *d, wchar_t c);
int ra2_putws(const wchar_t *s);
wchar_t *ra2_wmemcpy(wchar_t *d, const wchar_t *s, size_t n);
wchar_t *ra2_wmemmove(wchar_t *d, const wchar_t *s, size_t n);
wchar_t *ra2_wmemset(wchar_t *d, wchar_t c, size_t n);
int ra2_wmemcmp(const wchar_t *a, const wchar_t *b, size_t n);
wchar_t *ra2_wmemchr(const wchar_t *s, wchar_t c, size_t n);

#define wcslen ra2_wcslen
#define wcscpy ra2_wcscpy
#define wcsncpy ra2_wcsncpy
#define wcscat ra2_wcscat
#define wcsncat ra2_wcsncat
#define wcscmp ra2_wcscmp
#define wcsncmp ra2_wcsncmp
#define wcsicmp ra2_wcsicmp
#define _wcsicmp ra2_wcsicmp
#define wcsnicmp ra2_wcsnicmp
#define _wcsnicmp ra2_wcsnicmp
#define wcscoll ra2_wcscoll
#define _wcsicoll ra2_wcsicmp
#define wcschr ra2_wcschr
#define wcsrchr ra2_wcsrchr
#define wcsstr ra2_wcsstr
#define wcspbrk ra2_wcspbrk
#define wcscspn ra2_wcscspn
#define wcsspn ra2_wcsspn
#define wcstok ra2_wcstok
#define wcsupr ra2_wcsupr
#define _wcsupr ra2_wcsupr
#define wcslwr ra2_wcslwr
#define _wcslwr ra2_wcslwr
#define wcsdup ra2_wcsdup
#define _wcsdup ra2_wcsdup
#define _wcsrev ra2_wcsrev
#define _wcsset ra2_wcsset
#define wcstol ra2_wcstol
#define wcstoul ra2_wcstoul
#define wcstod ra2_wcstod
#define _wtoi ra2_wtoi
#define _wtol ra2_wtol
#define _wtof ra2_wtof
#define _itow ra2_itow
#define _ltow ra2_ltow
#define _ultow ra2_ultow
#define swprintf ra2_swprintf
#define vswprintf ra2_vswprintf
#define _snwprintf ra2_snwprintf
#define _vsnwprintf ra2_vsnwprintf
#define wprintf ra2_wprintf
#define fwprintf ra2_fwprintf
#define swscanf ra2_swscanf
#define wcstombs ra2_wcstombs
#define mbstowcs ra2_mbstowcs
#define mbtowc ra2_mbtowc
#define wctomb ra2_wctomb
#define _putws ra2_putws
#define wmemcpy ra2_wmemcpy
#define wmemmove ra2_wmemmove
#define wmemset ra2_wmemset
#define wmemcmp ra2_wmemcmp
#define wmemchr ra2_wmemchr

#ifdef __cplusplus
}
#ifdef _NATIVE_WCHAR_T_DEFINED
/* With a native wchar_t, VC6 code that mixes it with unsigned short still finds a match. */
typedef unsigned short ra2_u16;
#define RA2_W(p) reinterpret_cast<wchar_t *>(p)
#define RA2_CW(p) reinterpret_cast<const wchar_t *>(p)
#define RA2_U(p) reinterpret_cast<ra2_u16 *>(p)
inline size_t ra2_wcslen(const ra2_u16 *s) { return ra2_wcslen(RA2_CW(s)); }
inline ra2_u16 *ra2_wcscpy(ra2_u16 *d, const ra2_u16 *s) { return RA2_U(ra2_wcscpy(RA2_W(d), RA2_CW(s))); }
inline ra2_u16 *ra2_wcscpy(ra2_u16 *d, const wchar_t *s) { return RA2_U(ra2_wcscpy(RA2_W(d), s)); }
inline wchar_t *ra2_wcscpy(wchar_t *d, const ra2_u16 *s) { return ra2_wcscpy(d, RA2_CW(s)); }
inline ra2_u16 *ra2_wcsncpy(ra2_u16 *d, const ra2_u16 *s, size_t n) { return RA2_U(ra2_wcsncpy(RA2_W(d), RA2_CW(s), n)); }
inline ra2_u16 *ra2_wcsncpy(ra2_u16 *d, const wchar_t *s, size_t n) { return RA2_U(ra2_wcsncpy(RA2_W(d), s, n)); }
inline wchar_t *ra2_wcsncpy(wchar_t *d, const ra2_u16 *s, size_t n) { return ra2_wcsncpy(d, RA2_CW(s), n); }
inline ra2_u16 *ra2_wcscat(ra2_u16 *d, const ra2_u16 *s) { return RA2_U(ra2_wcscat(RA2_W(d), RA2_CW(s))); }
inline ra2_u16 *ra2_wcscat(ra2_u16 *d, const wchar_t *s) { return RA2_U(ra2_wcscat(RA2_W(d), s)); }
inline wchar_t *ra2_wcscat(wchar_t *d, const ra2_u16 *s) { return ra2_wcscat(d, RA2_CW(s)); }
inline ra2_u16 *ra2_wcsncat(ra2_u16 *d, const ra2_u16 *s, size_t n) { return RA2_U(ra2_wcsncat(RA2_W(d), RA2_CW(s), n)); }
inline int ra2_wcscmp(const ra2_u16 *a, const ra2_u16 *b) { return ra2_wcscmp(RA2_CW(a), RA2_CW(b)); }
inline int ra2_wcscmp(const ra2_u16 *a, const wchar_t *b) { return ra2_wcscmp(RA2_CW(a), b); }
inline int ra2_wcscmp(const wchar_t *a, const ra2_u16 *b) { return ra2_wcscmp(a, RA2_CW(b)); }
inline int ra2_wcsncmp(const ra2_u16 *a, const ra2_u16 *b, size_t n) { return ra2_wcsncmp(RA2_CW(a), RA2_CW(b), n); }
inline int ra2_wcsicmp(const ra2_u16 *a, const ra2_u16 *b) { return ra2_wcsicmp(RA2_CW(a), RA2_CW(b)); }
inline int ra2_wcsicmp(const ra2_u16 *a, const wchar_t *b) { return ra2_wcsicmp(RA2_CW(a), b); }
inline int ra2_wcsicmp(const wchar_t *a, const ra2_u16 *b) { return ra2_wcsicmp(a, RA2_CW(b)); }
inline int ra2_wcsnicmp(const ra2_u16 *a, const ra2_u16 *b, size_t n) { return ra2_wcsnicmp(RA2_CW(a), RA2_CW(b), n); }
inline ra2_u16 *ra2_wcschr(const ra2_u16 *s, wchar_t c) { return RA2_U(ra2_wcschr(RA2_CW(s), c)); }
inline ra2_u16 *ra2_wcsrchr(const ra2_u16 *s, wchar_t c) { return RA2_U(ra2_wcsrchr(RA2_CW(s), c)); }
inline ra2_u16 *ra2_wcsstr(const ra2_u16 *s, const ra2_u16 *t) { return RA2_U(ra2_wcsstr(RA2_CW(s), RA2_CW(t))); }
inline ra2_u16 *ra2_wcsupr(ra2_u16 *s) { return RA2_U(ra2_wcsupr(RA2_W(s))); }
inline ra2_u16 *ra2_wcslwr(ra2_u16 *s) { return RA2_U(ra2_wcslwr(RA2_W(s))); }
inline ra2_u16 *ra2_wcsdup(const ra2_u16 *s) { return RA2_U(ra2_wcsdup(RA2_CW(s))); }
inline int ra2_wtoi(const ra2_u16 *s) { return ra2_wtoi(RA2_CW(s)); }
inline ra2_u16 *ra2_itow(int v, ra2_u16 *b, int r) { return RA2_U(ra2_itow(v, RA2_W(b), r)); }
inline size_t ra2_wcstombs(char *d, const ra2_u16 *s, size_t n) { return ra2_wcstombs(d, RA2_CW(s), n); }
inline size_t ra2_mbstowcs(ra2_u16 *d, const char *s, size_t n) { return ra2_mbstowcs(RA2_W(d), s, n); }
inline int ra2_vswprintf(ra2_u16 *b, const wchar_t *f, va_list a) { return ra2_vswprintf(RA2_W(b), f, a); }
inline int ra2_vswprintf(ra2_u16 *b, const ra2_u16 *f, va_list a) { return ra2_vswprintf(RA2_W(b), RA2_CW(f), a); }
inline int ra2_vswprintf(wchar_t *b, const ra2_u16 *f, va_list a) { return ra2_vswprintf(b, RA2_CW(f), a); }
inline int ra2_swprintf(ra2_u16 *b, const wchar_t *f, ...) { va_list a; va_start(a, f); int r = ra2_vswprintf(RA2_W(b), f, a); va_end(a); return r; }
inline int ra2_swprintf(ra2_u16 *b, const ra2_u16 *f, ...) { va_list a; va_start(a, f); int r = ra2_vswprintf(RA2_W(b), RA2_CW(f), a); va_end(a); return r; }
inline int ra2_swprintf(wchar_t *b, const ra2_u16 *f, ...) { va_list a; va_start(a, f); int r = ra2_vswprintf(b, RA2_CW(f), a); va_end(a); return r; }
inline ra2_u16 *ra2_wmemcpy(ra2_u16 *d, const ra2_u16 *s, size_t n) { return RA2_U(ra2_wmemcpy(RA2_W(d), RA2_CW(s), n)); }
inline ra2_u16 *ra2_wmemset(ra2_u16 *d, wchar_t c, size_t n) { return RA2_U(ra2_wmemset(RA2_W(d), c, n)); }
#undef RA2_W
#undef RA2_CW
#undef RA2_U
#endif
namespace std {
using ::ra2_wcslen; using ::ra2_wcscpy; using ::ra2_wcsncpy; using ::ra2_wcscat; using ::ra2_wcsncat;
using ::ra2_wcscmp; using ::ra2_wcsncmp; using ::ra2_wcscoll; using ::ra2_wcschr; using ::ra2_wcsrchr;
using ::ra2_wcsstr; using ::ra2_wcspbrk; using ::ra2_wcscspn; using ::ra2_wcsspn; using ::ra2_wcstok;
using ::ra2_wcstol; using ::ra2_wcstoul; using ::ra2_wcstod; using ::ra2_swprintf; using ::ra2_vswprintf;
using ::ra2_swscanf; using ::ra2_wcstombs; using ::ra2_mbstowcs; using ::ra2_mbtowc; using ::ra2_wctomb;
using ::ra2_wmemcpy; using ::ra2_wmemmove; using ::ra2_wmemset; using ::ra2_wmemcmp; using ::ra2_wmemchr;
using ::ra2_wprintf; using ::ra2_fwprintf; using ::ra2_stricmp;
using ::ra2_sprintf; using ::ra2_vsprintf; using ::ra2_snprintf; using ::ra2_vsnprintf; using ::ra2_printf;
using ::ra2_vprintf; using ::ra2_fprintf; using ::ra2_vfprintf; using ::ra2_fopen;
}
#endif
