// SPDX-License-Identifier: MIT
// Definitions other objects of the game rely on that no source of the macOS build provides.
#include "always.h"
#include "rect.h"

// The shipped game's debug output does nothing.
void __cdecl DebugStringNoPrefix(char const *, ...) {}

// beacon.cpp declares this instantiation extern, so one object must provide it.
template Rect const Intersect<int>(Rect const &, Rect const &, int *, int *);
