/* <tchar.h> on Linux: the narrow-character build (no _UNICODE). */
#ifndef MA2_LINUX_TCHAR_H
#define MA2_LINUX_TCHAR_H
#include <windows.h>
#ifndef _T
#define _T(x)       x
#define _TEXT(x)    x
#endif
typedef char _TCHAR;
#ifndef TCHAR
typedef char TCHAR;
#endif
#define _tcslen     strlen
#define _tcscpy     strcpy
#define _tcscmp     strcmp
#define _tcsicmp    strcasecmp
#define _tcsncpy    strncpy
#define _stprintf   sprintf
#endif
