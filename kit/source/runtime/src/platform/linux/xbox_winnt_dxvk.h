/* xbox_winnt_dxvk.h -- the Win32 type vocabulary on Linux, for this port.
 *
 * Direct3D 11 is DXVK's native build, whose headers bring their own Win32 types (windows_base.h). The renderer, the
 * video player and the PC layer all use Direct3D, and the rest of the runtime shares structures and functions with
 * them, so there is one vocabulary: DXVK's, plus the NT and synchronisation types the toolkit adds (from
 * xbox_winnt.h, layouts unchanged). xbox_winnt.h comes here when MA2_DXVK_VOCAB is set (msvc_compat.h sets it).
 *
 * WCHAR is DXVK's: wchar_t, 32-bit. Host text (paths, settings, logs) is wchar_t, as it is on Windows where both are
 * 16-bit, so L"..." and the C library's wcs* functions agree with it. Guest (Xbox) text is UTF-16: XBOX_WCHAR,
 * uint16_t, at the few places the kernel reads or writes it. */
#ifndef MA2_XBOX_WINNT_DXVK_H
#define MA2_XBOX_WINNT_DXVK_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include <windows_base.h>       /* DXVK: include/native/windows */
#include <unknwn.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Guest UTF-16. */
typedef uint16_t XBOX_WCHAR;

#define __cdecl
#define __fastcall
#define __thiscall
#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef IN
#define IN
#endif
#ifndef OUT
#define OUT
#endif
#ifndef OPTIONAL
#define OPTIONAL
#endif

typedef ULONG              ACCESS_MASK, *PACCESS_MASK;
typedef uint8_t            BOOLEAN, *PBOOLEAN;
typedef char               CCHAR, *PCHAR, *PSTR;
typedef double             DOUBLE;
typedef uint64_t           DWORDLONG, ULONG64, *PULONGLONG;
typedef int64_t            LONG64, *PLONGLONG;
typedef uintptr_t          DWORD_PTR, HALF_PTR, *PULONG_PTR, *PSIZE_T;
typedef intptr_t           SSIZE_T, *PLONG_PTR;
typedef void              *HBITMAP, *HICON, *HMENU, *HCURSOR, *HGLOBAL, *HLOCAL;
typedef LONG_PTR           LRESULT;
typedef UINT_PTR           WPARAM;
typedef LONG_PTR           LPARAM;
typedef LONG               NTSTATUS;
typedef BYTE              *PBYTE, *LPBYTE;
typedef BOOL              *PBOOL;
typedef DWORD             *PDWORD;
typedef HANDLE            *PHANDLE;
typedef INT               *PINT;
typedef UINT              *PUINT;
typedef LONG              *PLONG;
typedef ULONG             *PULONG;
typedef SHORT             *PSHORT;
typedef USHORT            *PUSHORT;
typedef WORD              *PWORD;
typedef WCHAR             *PWCHAR;
typedef const WCHAR       *PCWSTR;
typedef const void        *PCVOID;
typedef POINT             *PPOINT;
typedef LARGE_INTEGER     *PLARGE_INTEGER;
typedef GUID              *LPGUID, *PGUID;
typedef GUID               CLSID;
typedef WORD              *LPWORD;
typedef INT               *LPINT;
typedef uint64_t           DWORD64, *PDWORD64, *PULONG64;
typedef DWORD_PTR         *PDWORD_PTR;
typedef IUnknown          *LPUNKNOWN;
typedef int8_t             INT8, *PINT8;
typedef int16_t            INT16, *PINT16;
typedef int32_t            INT32, *PINT32;
typedef int64_t            INT64, *PINT64;
typedef uint8_t            UINT8, *PUINT8;
typedef uint16_t           UINT16, *PUINT16;
typedef uint32_t           UINT32, *PUINT32;
typedef uint64_t           UINT64, *PUINT64;
typedef int32_t            LONG32;
typedef uint32_t           ULONG32, DWORD32;

typedef union _ULARGE_INTEGER {
    struct { DWORD LowPart; DWORD HighPart; };
    struct { DWORD LowPart; DWORD HighPart; } u;
    ULONGLONG QuadPart;
} ULARGE_INTEGER, *PULARGE_INTEGER;

typedef struct _RTL_CRITICAL_SECTION {
    void     *DebugInfo;
    LONG      LockCount;
    LONG      RecursionCount;
    void     *OwningThread;
    void     *LockSemaphore;
    ULONG_PTR SpinCount;
    uint8_t   _backing[40];   /* room for a pthread_mutex_t */
} RTL_CRITICAL_SECTION, *PRTL_CRITICAL_SECTION,
  CRITICAL_SECTION,     *PCRITICAL_SECTION, *LPCRITICAL_SECTION;

typedef struct { PVOID Ptr; } CONDITION_VARIABLE, *PCONDITION_VARIABLE;
#define CONDITION_VARIABLE_INIT { NULL }
typedef struct { PVOID Ptr; } SRWLOCK, *PSRWLOCK;
#define SRWLOCK_INIT { NULL }
typedef struct { PVOID Ptr; } INIT_ONCE, *PINIT_ONCE, *LPINIT_ONCE;
#define INIT_ONCE_STATIC_INIT { NULL }

typedef struct _FILETIME { DWORD dwLowDateTime; DWORD dwHighDateTime; } FILETIME, *PFILETIME, *LPFILETIME;
typedef struct _SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
} SYSTEMTIME, *PSYSTEMTIME, *LPSYSTEMTIME;

/* The toolkit's register snapshot for fault handlers (xbox_winnt.h). */
typedef union Register { uint32_t X; uint8_t SR[4]; } REG;
typedef uint32_t IREG;
typedef struct ProcessorCONTEXT {
    REG EAX, EBX, ECX, EDX;
    IREG ESI, EDI, ESP, EBP, EIP, EFlags;
} *PCONTEXT;

#ifndef NULL
#define NULL ((void *)0)
#endif
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#ifndef INVALID_HANDLE_VALUE
#define INVALID_HANDLE_VALUE ((HANDLE)(LONG_PTR)-1)
#endif
#ifndef INFINITE
#define INFINITE 0xFFFFFFFFu
#endif
#ifndef LOWORD
#define LOWORD(l)  ((WORD)((DWORD_PTR)(l) & 0xFFFF))
#define HIWORD(l)  ((WORD)(((DWORD_PTR)(l) >> 16) & 0xFFFF))
#define LOBYTE(w)  ((BYTE)((DWORD_PTR)(w) & 0xFF))
#define HIBYTE(w)  ((BYTE)(((DWORD_PTR)(w) >> 8) & 0xFF))
#define MAKEWORD(a,b)  ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a,b)  ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#endif

#ifdef __cplusplus
}
#endif

#include "../win32_compat.h"

#endif
