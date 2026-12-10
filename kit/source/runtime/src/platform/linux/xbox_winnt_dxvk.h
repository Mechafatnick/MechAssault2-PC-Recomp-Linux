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
#ifndef __cplusplus
/* DXVK's headers are written for C++: THIS and THIS_ are empty, so the C view of every DECLARE_INTERFACE interface
 * (d3d11shader.h, d3dcompiler.h) would lose its This parameter. In C they are what Windows' objbase.h makes them. */
#undef THIS_
#undef THIS
#define THIS_ INTERFACE *This,
#define THIS  INTERFACE *This
#endif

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

/* The x64 CONTEXT, as Windows lays it out: the vectored exception handlers (MMIO traps, watchpoints, the crash report)
 * and the profilers read and change it, and win32_host_seh.c fills it from the signal's ucontext and writes it back. */
typedef struct __attribute__((aligned(16))) _M128A { uint64_t Low; int64_t High; } M128A, *PM128A;
typedef struct __attribute__((aligned(16))) _XSAVE_FORMAT {
    WORD ControlWord, StatusWord; BYTE TagWord, Reserved1; WORD ErrorOpcode; DWORD ErrorOffset; WORD ErrorSelector,
    Reserved2; DWORD DataOffset; WORD DataSelector, Reserved3; DWORD MxCsr, MxCsr_Mask; M128A FloatRegisters[8];
    M128A XmmRegisters[16]; BYTE Reserved4[96];
} XSAVE_FORMAT, XMM_SAVE_AREA32, *PXMM_SAVE_AREA32;
typedef struct __attribute__((aligned(16))) _CONTEXT {
    uint64_t P1Home, P2Home, P3Home, P4Home, P5Home, P6Home;
    DWORD ContextFlags, MxCsr;
    WORD SegCs, SegDs, SegEs, SegFs, SegGs, SegSs;
    DWORD EFlags;
    uint64_t Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;
    uint64_t Rax, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi, R8, R9, R10, R11, R12, R13, R14, R15;
    uint64_t Rip;
    union {
        XMM_SAVE_AREA32 FltSave;
        struct {
            M128A Header[2], Legacy[8];
            M128A Xmm0, Xmm1, Xmm2, Xmm3, Xmm4, Xmm5, Xmm6, Xmm7, Xmm8, Xmm9, Xmm10, Xmm11, Xmm12, Xmm13, Xmm14, Xmm15;
        };
    };
    M128A VectorRegister[26];
    uint64_t VectorControl, DebugControl, LastBranchToRip, LastBranchFromRip, LastExceptionToRip, LastExceptionFromRip;
} CONTEXT, *PCONTEXT, *LPCONTEXT;
#define CONTEXT_AMD64           0x00100000L
#define CONTEXT_CONTROL         (CONTEXT_AMD64 | 0x1L)
#define CONTEXT_INTEGER         (CONTEXT_AMD64 | 0x2L)
#define CONTEXT_SEGMENTS        (CONTEXT_AMD64 | 0x4L)
#define CONTEXT_FLOATING_POINT  (CONTEXT_AMD64 | 0x8L)
#define CONTEXT_DEBUG_REGISTERS (CONTEXT_AMD64 | 0x10L)
#define CONTEXT_FULL            (CONTEXT_CONTROL | CONTEXT_INTEGER | CONTEXT_FLOATING_POINT)
#define CONTEXT_ALL             (CONTEXT_FULL | CONTEXT_SEGMENTS | CONTEXT_DEBUG_REGISTERS)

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
