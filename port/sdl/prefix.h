// SPDX-License-Identifier: MIT
// Forced into every source of the macOS (SDL) build; the Windows builds never read it.
#pragma once

#ifndef RA2_SDL
#define RA2_SDL 1
#endif

#include "win32.h"
#include "ptrint.h"

#ifdef RA2_LONG32
// The game's structures and file formats assume a 32-bit long, as on Windows. The system
// headers are read first, so only the game's own text sees the narrower type.
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <wchar.h>
#include <sys/timeb.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <typeinfo>
#include <string>
#include <vector>
#include <deque>
#include <algorithm>
#include "ra2_sdl.h"
// The game tests BIG_ENDIAN for a big-endian target; the host headers define it as a constant.
#undef BIG_ENDIAN
// Bitfields are laid out as VC6 does, so game structures match their file formats.
#pragma ms_struct on
#define long int
#endif
