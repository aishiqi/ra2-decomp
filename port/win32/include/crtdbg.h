// SPDX-License-Identifier: MIT
// Debug CRT (<crtdbg.h>); the port builds as release, so the reporting macros are empty.
#pragma once
#include "crt_compat.h"

#ifdef __cplusplus
extern "C" {
#endif

#define _CRT_WARN 0
#define _CRT_ERROR 1
#define _CRT_ASSERT 2
#define _CRTDBG_ALLOC_MEM_DF 0x01
#define _CRTDBG_DELAY_FREE_MEM_DF 0x02
#define _CRTDBG_CHECK_ALWAYS_DF 0x04
#define _CRTDBG_CHECK_CRT_DF 0x10
#define _CRTDBG_LEAK_CHECK_DF 0x20
#define _CRTDBG_REPORT_FLAG (-1)
#define _CRTDBG_MODE_FILE 0x1
#define _CRTDBG_MODE_DEBUG 0x2
#define _CRTDBG_MODE_WNDW 0x4
#define _NORMAL_BLOCK 1

int _CrtDbgReport(int type, const char *file, int line, const char *module, const char *fmt, ...);
static inline int _CrtSetDbgFlag(int flag) { (void)flag; return 0; }
static inline int _CrtSetReportMode(int type, int mode) { (void)type; (void)mode; return 0; }
static inline int _CrtCheckMemory(void) { return 1; }
static inline int _CrtDumpMemoryLeaks(void) { return 0; }
static inline int _CrtIsValidHeapPointer(const void *p) { return p != 0; }
static inline int _CrtIsValidPointer(const void *p, unsigned int n, int rw) { (void)n; (void)rw; return p != 0; }

#define _ASSERT(expr) ((void)0)
#define _ASSERTE(expr) ((void)0)
#define _RPT0(t, m) ((void)0)
#define _RPT1(t, m, a) ((void)0)
#define _RPT2(t, m, a, b) ((void)0)
#define _RPT3(t, m, a, b, c) ((void)0)
#define _RPT4(t, m, a, b, c, d) ((void)0)
#define _RPTF0(t, m) ((void)0)
#define _RPTF1(t, m, a) ((void)0)
#define _RPTF2(t, m, a, b) ((void)0)
#define _CrtDbgBreak() ((void)0)

#ifdef __cplusplus
}
#endif
