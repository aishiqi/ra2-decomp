// SPDX-License-Identifier: MIT
// File sharing modes (<share.h>); macOS has no mandatory sharing, so they are accepted and ignored.
#pragma once
#include "crt_compat.h"
#include "io.h"

#define _SH_COMPAT 0x00
#define _SH_DENYRW 0x10
#define _SH_DENYWR 0x20
#define _SH_DENYRD 0x30
#define _SH_DENYNO 0x40
#define SH_COMPAT _SH_COMPAT
#define SH_DENYRW _SH_DENYRW
#define SH_DENYWR _SH_DENYWR
#define SH_DENYRD _SH_DENYRD
#define SH_DENYNO _SH_DENYNO
