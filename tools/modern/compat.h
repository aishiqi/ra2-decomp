// SPDX-License-Identifier: MIT
// Forced into every C++ source by tools/modern/build.py; VC6 never reads it.
#pragma once

#include <stdlib.h>

// VC6 had only abs(int), so an unsigned argument converted to int.
inline int abs(unsigned int value) { return abs((int)value); }
