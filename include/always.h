// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).
#pragma once

#pragma warning(disable : 4530)

#ifdef _DEBUG
#define STEVES_NEW_CATCHER

#ifdef _MSC_VER
#ifdef STEVES_NEW_CATCHER

#include <crtdbg.h>
#include <cstdlib>
#include <malloc.h>

#define   malloc(s)         _malloc_dbg(s, _NORMAL_BLOCK, __FILE__, __LINE__)
#define   calloc(c, s)      _calloc_dbg(c, s, _NORMAL_BLOCK, __FILE__, __LINE__)
#define   realloc(p, s)     _realloc_dbg(p, s, _NORMAL_BLOCK, __FILE__, __LINE__)
#define   _expand(p, s)     _expand_dbg(p, s, _NORMAL_BLOCK, __FILE__, __LINE__)
#define   free(p)           _free_dbg(p, _NORMAL_BLOCK)
#define   _msize(p)         _msize_dbg(p, _NORMAL_BLOCK)

void * __cdecl operator new(unsigned int size);
void __cdecl operator delete(void * ptr);

#endif
#endif
#endif

#if defined (__ICL)
#pragma warning (3)
#pragma warning ( disable: 981 )
#pragma warning ( disable: 279 )
#pragma warning ( disable: 271 )
#pragma warning ( disable: 171 )
#pragma warning ( disable: 1 )
#endif

#if defined(_MSC_VER)
#define WWINLINE __forceinline
#else
#define WWINLINE inline
#endif

#define NOMINMAX

#ifndef MAX
#define MAX(a,b)            (((a) > (b)) ? (a) : (b))
#endif

#ifndef MIN
#define MIN(a,b)            (((a) < (b)) ? (a) : (b))
#endif

#ifdef min
#undef min
#endif

#ifdef max
#undef max
#endif

template <class T> T min(T a,T b)
{
	if (a<b) {
		return(a);
	} else {
		return(b);
	}
}

template <class T> T max(T a,T b)
{
	if (a>b) {
		return(a);
	} else {
		return(b);
	}
}

#include "visualc.h"

#ifndef RA2_SDL
#define PtrUInt unsigned int
#define PtrInt int
#endif

#ifndef	NULL
	#define	NULL		0
#endif

#ifndef ARRAY_SIZE
#define	ARRAY_SIZE(x)		int(sizeof(x)/sizeof(x[0]))
#endif

#ifndef size_of
#define size_of(typ,id) sizeof(((typ*)0)->id)
#endif

#ifndef OFFSET_OF
#define OFFSET_OF(typ,m)	((size_t)&(((typ*)0)->m))
#endif

#ifndef strcmpi
#define strcmpi stricmp
#endif
#ifndef _strupr
#define _strupr strupr
#endif
#ifndef _stricmp
#define _stricmp stricmp
#endif

#ifndef __INTELLISENSE__
#define override
#endif
