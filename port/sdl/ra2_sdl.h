// SPDX-License-Identifier: MIT
// Includes SDL as the macOS build: hides the game's WIN32 macro and presents clang as GCC-compatible,
// which the system headers require under Microsoft compatibility mode.
#pragma once

#pragma push_macro("WIN32")
#undef WIN32
#ifndef __GNUC__
#define __GNUC__ 4
#define __GNUC_MINOR__ 2
#define RA2_SDL_DEFINED_GNUC
#endif
#include <SDL.h>
#ifdef RA2_SDL_DEFINED_GNUC
#undef __GNUC__
#undef __GNUC_MINOR__
#undef RA2_SDL_DEFINED_GNUC
#endif
#pragma pop_macro("WIN32")
