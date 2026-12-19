// SPDX-License-Identifier: MIT
// Console I/O (<conio.h>) on the process's standard streams.
#pragma once
#include "crt_compat.h"

#ifdef __cplusplus
extern "C" {
#endif

int kbhit(void);
int getch(void);
int getche(void);
int ungetch(int c);
int putch(int c);
int cprintf(const char *fmt, ...);
int cputs(const char *s);
#define _kbhit kbhit
#define _getch getch
#define _getche getche
#define _ungetch ungetch
#define _putch putch
#define _cprintf cprintf
#define _cputs cputs

#ifdef __cplusplus
}
#endif
