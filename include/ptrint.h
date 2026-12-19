// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

// Integers that hold an address: 32 bits in the Windows builds, pointer-sized under RA2_SDL.
#ifdef RA2_SDL
#include <stdint.h>
typedef uintptr_t PtrUInt;
typedef intptr_t PtrInt;
#elif !defined(PtrUInt)
#define PtrUInt unsigned int
#define PtrInt int
#endif
