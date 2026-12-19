// SPDX-License-Identifier: MIT
// Microsoft's <new.h>: the operator-new failure handler.
#pragma once
#include <new>
#include "crt_compat.h"

#ifdef __cplusplus
typedef int(__cdecl *_PNH)(size_t);
_PNH _set_new_handler(_PNH handler);
int _set_new_mode(int mode);
int _query_new_mode(void);
_PNH _query_new_handler(void);
#endif
