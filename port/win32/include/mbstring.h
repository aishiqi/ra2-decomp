// SPDX-License-Identifier: MIT
// Multibyte strings (<mbstring.h>) for the single-byte code page the port runs in.
#pragma once
#include "crt_compat.h"

#ifdef __cplusplus
extern "C" {
#endif

unsigned int _mbsnccnt(const unsigned char *string, unsigned int count);
unsigned int _mbsnbcnt(const unsigned char *string, unsigned int count);
unsigned char *_mbsinc(const unsigned char *s);
unsigned char *_mbsdec(const unsigned char *start, const unsigned char *s);
size_t _mbslen(const unsigned char *s);
unsigned char *_mbschr(const unsigned char *s, unsigned int c);
unsigned char *_mbsrchr(const unsigned char *s, unsigned int c);
unsigned char *_mbsstr(const unsigned char *s, const unsigned char *sub);
int _mbscmp(const unsigned char *a, const unsigned char *b);
int _mbsicmp(const unsigned char *a, const unsigned char *b);
int _mbsnicmp(const unsigned char *a, const unsigned char *b, size_t n);
unsigned char *_mbscpy(unsigned char *d, const unsigned char *s);
unsigned char *_mbsncpy(unsigned char *d, const unsigned char *s, size_t n);
int _ismbblead(unsigned int c);
int _ismbbtrail(unsigned int c);

#ifdef __cplusplus
}
#endif
