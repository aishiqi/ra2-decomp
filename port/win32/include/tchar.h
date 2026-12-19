// SPDX-License-Identifier: MIT
// Generic-text mappings (<tchar.h>) for a narrow-character build.
#pragma once
#include "crt_compat.h"

#ifndef _T
#define _T(x) x
#endif
#ifndef _TEXT
#define _TEXT(x) x
#endif
#ifndef __T
#define __T(x) x
#endif
typedef char _TCHAR;
typedef unsigned char _TUCHAR;
typedef char _TSCHAR;
typedef int _TINT;
#define _TEOF EOF
#define _tcslen strlen
#define _tcscpy strcpy
#define _tcsncpy strncpy
#define _tcscat strcat
#define _tcsncat strncat
#define _tcscmp strcmp
#define _tcsncmp strncmp
#define _tcsicmp ra2_stricmp
#define _tcsnicmp ra2_strnicmp
#define _tcschr strchr
#define _tcsrchr strrchr
#define _tcsstr strstr
#define _tcstok strtok
#define _tcsdup strdup
#define _tcsupr strupr
#define _tcslwr strlwr
#define _tcstol strtol
#define _tcstoul strtoul
#define _tstoi atoi
#define _ttoi atoi
#define _ttol atol
#define _stprintf sprintf
#define _sntprintf snprintf
#define _vstprintf vsprintf
#define _vsntprintf vsnprintf
#define _tprintf printf
#define _ftprintf fprintf
#define _stscanf sscanf
#define _tfopen fopen
#define _itot itoa
#define _tmain main
#define _tWinMain WinMain
#define _istspace isspace
#define _istdigit isdigit
#define _istalpha isalpha
#define _istalnum isalnum
#define _istupper isupper
#define _istlower islower
#define _totupper toupper
#define _totlower tolower
#define _tcsinc(p) ((p) + 1)
#define _tcsnextc(p) ((unsigned int)*(const unsigned char *)(p))
