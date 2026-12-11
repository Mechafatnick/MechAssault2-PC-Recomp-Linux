/* msvc_compat.h -- MSVC's language extensions and CRT names, for GCC and Clang on Linux.
 *
 * Force-included ahead of every runtime and game unit on Linux (-include, cmake/linux.cmake), so the sources stay
 * as they are on Windows: __declspec(thread), _InterlockedExchange, __rdtsc, sprintf_s and the rest mean here what
 * they mean to MSVC. The Win32 API itself is the platform layer's (win32_compat.h, through <windows.h> in
 * platform/linux/include); this file is only the compiler and its C library.
 *
 * Never included on Windows. */
#ifndef MA2_MSVC_COMPAT_H
#define MA2_MSVC_COMPAT_H
#if !defined(_WIN32)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
/* One Win32 vocabulary, DXVK's (platform/linux/xbox_winnt_dxvk.h). */
#define MA2_DXVK_VOCAB 1
/* This port: Linux, with the Windows renderer (Direct3D 11) on DXVK. Where a source keeps its Windows path on
 * Linux too, the test is `defined(_WIN32) || defined(MA2_LINUX)`. */
#define MA2_LINUX 1
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <wctype.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <x86intrin.h>
#include <cpuid.h>

/* ---- The C library's path functions take Windows paths (platform/linux/win32_host.c) -------------------------- */
/* The Windows code builds paths from GetModuleFileName and the known folders, which come back in Windows form
 * ("Z:\home\..."); these resolve them as CreateFile does. Paths already in Linux form pass through unchanged. */
#ifdef __cplusplus
extern "C" {
#endif
FILE *ma2_fopen(const char *path, const char *mode);
FILE *ma2_wfopen(const wchar_t *path, const wchar_t *mode);
FILE *ma2_freopen(const char *path, const char *mode, FILE *stream);
FILE *ma2_wfreopen(const wchar_t *path, const wchar_t *mode, FILE *stream);
int   ma2_remove(const char *path);
int   ma2_wremove(const wchar_t *path);
int   ma2_rename(const char *from, const char *to);
#ifdef __cplusplus
}
namespace std { using ::ma2_fopen; using ::ma2_freopen; using ::ma2_remove; using ::ma2_rename; }
#endif
#define fopen    ma2_fopen
#define _wfopen  ma2_wfopen
#define freopen  ma2_freopen
#define _wfreopen ma2_wfreopen
#define remove   ma2_remove
#define _wremove ma2_wremove
#define rename   ma2_rename

/* ---- Calling conventions: one convention on x86-64 ------------------------------------------------------------ */
#ifndef __cdecl
#define __cdecl
#endif
#ifndef __stdcall
#define __stdcall
#endif
#ifndef __fastcall
#define __fastcall
#endif
#ifndef __thiscall
#define __thiscall
#endif
#ifndef __vectorcall
#define __vectorcall
#endif

/* ---- __declspec ---------------------------------------------------------------------------------------------- */
#define __declspec(x)               MA2_DECLSPEC_##x
#define MA2_DECLSPEC_thread         __thread
#define MA2_DECLSPEC_selectany      __attribute__((weak))
#define MA2_DECLSPEC_noinline       __attribute__((noinline))
#define MA2_DECLSPEC_noreturn       __attribute__((noreturn))
#define MA2_DECLSPEC_dllexport      __attribute__((visibility("default")))
#define MA2_DECLSPEC_dllimport
#define MA2_DECLSPEC_novtable
#define MA2_DECLSPEC_restrict
#define MA2_DECLSPEC_noalias
#define MA2_DECLSPEC_naked          __attribute__((naked))
#define MA2_DECLSPEC_align(n)       __attribute__((aligned(n)))
#define MA2_DECLSPEC_deprecated(...) __attribute__((deprecated))
/* __declspec(allocate(".CRT$XCU")): a pointer to a function the CRT runs before main. Each site also needs
 * MA2_CRT_INIT (below) on Linux; the allocate itself becomes "keep this". */
#define MA2_DECLSPEC_allocate(s)    __attribute__((used))
/* A function MSVC's CRT would run from .CRT$XCU: a constructor here. */
#define MA2_CRT_INIT(fn)            static void __attribute__((constructor)) fn##_ma2_ctor(void) { fn(); }

#ifndef __forceinline
#define __forceinline               __inline__ __attribute__((always_inline))
#endif
#ifndef __inline
#define __inline                    __inline__
#endif
#define __noop(...)                 ((void)0)
#define __assume(e)                 do { if (!(e)) __builtin_unreachable(); } while (0)
#define _ReturnAddress()            __builtin_return_address(0)
#define _AddressOfReturnAddress()   ((void *)((char *)__builtin_frame_address(0) + sizeof(void *)))
#define _ReadWriteBarrier()         __asm__ __volatile__("" ::: "memory")
#define _WriteBarrier()             __asm__ __volatile__("" ::: "memory")
#define _ReadBarrier()              __asm__ __volatile__("" ::: "memory")
#define MemoryBarrier()             __sync_synchronize()
#define __faststorefence()          __sync_synchronize()
#ifndef UNREFERENCED_PARAMETER
#define UNREFERENCED_PARAMETER(p)   ((void)(p))
#endif
#define _countof(a)                 (sizeof(a) / sizeof((a)[0]))
#ifndef __int64
#define __int64                     long long
#endif
#define __int32                     int
#define __int16                     short
#define __int8                      char
#define __ptr64
#define __unaligned

/* ---- Intrinsics -------------------------------------------------------------------------------------------- */
/* <cpuid.h> has __cpuid as a five-argument macro; MSVC's takes an array. GCC 11+ and Clang 17+ also give
 * __cpuidex in MSVC's form. */
#undef __cpuid
static __inline__ void __cpuid(int info[4], int leaf)
{
    __cpuid_count(leaf, 0, info[0], info[1], info[2], info[3]);
}
static __inline__ unsigned char _BitScanForward(unsigned long *index, unsigned long mask)
{
    if (!mask) return 0;
    *index = (unsigned long)__builtin_ctzl(mask);
    return 1;
}
static __inline__ unsigned char _BitScanReverse(unsigned long *index, unsigned long mask)
{
    if (!mask) return 0;
    *index = (unsigned long)(63 - __builtin_clzl(mask));
    return 1;
}
static __inline__ unsigned char _BitScanForward64(unsigned long *index, unsigned long long mask)
{
    if (!mask) return 0;
    *index = (unsigned long)__builtin_ctzll(mask);
    return 1;
}
static __inline__ unsigned char _BitScanReverse64(unsigned long *index, unsigned long long mask)
{
    if (!mask) return 0;
    *index = (unsigned long)(63 - __builtin_clzll(mask));
    return 1;
}
static __inline__ unsigned long long _umul128(unsigned long long a, unsigned long long b, unsigned long long *high)
{
    unsigned __int128 r = (unsigned __int128)a * b;
    *high = (unsigned long long)(r >> 64);
    return (unsigned long long)r;
}
#define _byteswap_ushort(x)         __builtin_bswap16(x)
#define _byteswap_ulong(x)          __builtin_bswap32(x)
#define _byteswap_uint64(x)         __builtin_bswap64(x)
#ifndef _rotl
#define _rotl(x, n)                 __rold((unsigned)(x), (n))
#define _rotr(x, n)                 __rord((unsigned)(x), (n))
#endif
#define __popcnt(x)                 ((unsigned)__builtin_popcount(x))
#define __popcnt64(x)               ((unsigned long long)__builtin_popcountll(x))

/* The _Interlocked* intrinsics. The Interlocked* functions without the underscore are the platform layer's. */
#define _InterlockedExchange(p, v)             __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedExchangeAdd(p, v)          __atomic_fetch_add((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedIncrement(p)               __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define _InterlockedDecrement(p)               __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define _InterlockedOr(p, v)                   __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedAnd(p, v)                  __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedCompareExchange(p, x, c)   __sync_val_compare_and_swap((p), (c), (x))
#define _InterlockedCompareExchange64(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
/* The 64-bit and pointer forms (the 32-bit ones are win32_compat.h's functions). */
#define InterlockedExchange64(p, v)            __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedExchangeAdd64(p, v)         __atomic_fetch_add((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedExchangeAdd64(p, v)        __atomic_fetch_add((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedAdd64(p, v)                 __atomic_add_fetch((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement64(p)              __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement64(p)              __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedAnd64(p, v)                 __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedAnd64(p, v)                __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedOr64(p, v)                  __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedOr64(p, v)                 __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedExchangePointer(p, v)       ((void *)__atomic_exchange_n((void *volatile *)(p), (void *)(v), __ATOMIC_SEQ_CST))
#define _InterlockedExchangePointer             InterlockedExchangePointer
#define YieldProcessor()                       _mm_pause()
#define _lock_file(f)                          flockfile(f)
#define _unlock_file(f)                        funlockfile(f)

/* ---- CRT: the _s functions and MSVC's names for POSIX ones ------------------------------------------------- */
#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif
typedef int errno_t;

static __inline__ errno_t strncpy_s(char *dst, size_t size, const char *src, size_t count)
{
    size_t n;
    if (!dst || !size) return EINVAL;
    n = src ? strnlen(src, count == _TRUNCATE ? size - 1 : count) : 0;
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
    return 0;
}
static __inline__ errno_t strcpy_s(char *dst, size_t size, const char *src)
{
    return strncpy_s(dst, size, src, _TRUNCATE);
}
static __inline__ errno_t strcat_s(char *dst, size_t size, const char *src)
{
    size_t have = dst ? strnlen(dst, size) : size;
    if (have >= size) return EINVAL;
    return strncpy_s(dst + have, size - have, src, _TRUNCATE);
}
static __inline__ errno_t strncat_s(char *dst, size_t size, const char *src, size_t count)
{
    size_t have = dst ? strnlen(dst, size) : size;
    if (have >= size) return EINVAL;
    return strncpy_s(dst + have, size - have, src, count);
}
static __inline__ int vsprintf_s(char *dst, size_t size, const char *fmt, va_list ap)
{
    int n = vsnprintf(dst, size, fmt, ap);
    return (n < 0 || (size_t)n >= size) ? -1 : n;
}
static __inline__ int _vsnprintf_s(char *dst, size_t size, size_t count, const char *fmt, va_list ap)
{
    size_t lim = (count == _TRUNCATE || count >= size) ? size : count + 1;
    int n = vsnprintf(dst, lim, fmt, ap);
    return (n < 0 || (size_t)n >= lim) ? -1 : n;
}
static __inline__ int sprintf_s(char *dst, size_t size, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsprintf_s(dst, size, fmt, ap);
    va_end(ap);
    return n;
}
static __inline__ int _snprintf_s(char *dst, size_t size, size_t count, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = _vsnprintf_s(dst, size, count, fmt, ap);
    va_end(ap);
    return n;
}
#define _snprintf                   snprintf
#define _vsnprintf                  vsnprintf
#define _vscprintf(f, a)            vsnprintf(NULL, 0, (f), (a))
#define _strdup                     strdup
#define _strlwr(s)                  ma2_strlwr(s)
#define _strupr(s)                  ma2_strupr(s)
#define _itoa(v, b, r)              ma2_itoa((v), (b), (r))
#define _atoi64                     atoll
#define _strtoi64                   strtoll
#define _strtoui64                  strtoull
#define stricmp                     strcasecmp
#define strnicmp                    strncasecmp
#define _wcsicmp                    wcscasecmp
#define _wcsnicmp                   wcsncasecmp
#define _wcsdup                     wcsdup
#define _wtoi(s)                    ((int)wcstol((s), NULL, 10))
#define _fileno                     fileno
#define _isatty                     isatty
#define _getpid                     getpid
#define _fseeki64                   fseeko
#define _ftelli64                   ftello
#define _unlink                     unlink
#define _access                     access
#define _strtime_s(b, n)            ma2_strtime((b), (n))
#define _TRUNCATE_UNUSED            0
static __inline__ char *ma2_strlwr(char *s) { for (char *p = s; p && *p; p++) *p = (char)tolower((unsigned char)*p); return s; }
static __inline__ char *ma2_strupr(char *s) { for (char *p = s; p && *p; p++) *p = (char)toupper((unsigned char)*p); return s; }
static __inline__ char *ma2_itoa(int v, char *buf, int radix)
{
    if (radix == 16) sprintf(buf, "%x", (unsigned)v); else sprintf(buf, "%d", v);
    return buf;
}
static __inline__ errno_t ma2_strtime(char *buf, size_t n)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(buf, n, "%H:%M:%S", &tm);
    return 0;
}
static __inline__ errno_t localtime_s(struct tm *out, const time_t *t) { return localtime_r(t, out) ? 0 : EINVAL; }
static __inline__ errno_t gmtime_s(struct tm *out, const time_t *t) { return gmtime_r(t, out) ? 0 : EINVAL; }
static __inline__ errno_t _localtime64_s(struct tm *out, const long long *t) { time_t tt = (time_t)*t; return localtime_s(out, &tt); }
#define _time64(p)                  ((long long)time((time_t *)(p)))
#define __time64_t                  long long
static __inline__ errno_t fopen_s(FILE **f, const char *name, const char *mode)
{
    *f = fopen(name, mode);
    return *f ? 0 : errno;
}
static __inline__ errno_t _dupenv_s(char **out, size_t *len, const char *name)
{
    const char *v = getenv(name);
    *out = v ? strdup(v) : NULL;
    if (len) *len = v ? strlen(v) + 1 : 0;
    return 0;
}
static __inline__ errno_t getenv_s(size_t *len, char *buf, size_t size, const char *name)
{
    const char *v = getenv(name);
    if (len) *len = v ? strlen(v) + 1 : 0;
    if (buf && size) strncpy_s(buf, size, v ? v : "", _TRUNCATE);
    return 0;
}
static __inline__ errno_t _putenv_s(const char *name, const char *value)
{
    return (value && *value) ? setenv(name, value, 1) : unsetenv(name);
}
static __inline__ errno_t memcpy_s(void *dst, size_t size, const void *src, size_t n)
{
    if (n > size) return ERANGE;
    memcpy(dst, src, n);
    return 0;
}
static __inline__ errno_t memmove_s(void *dst, size_t size, const void *src, size_t n)
{
    if (n > size) return ERANGE;
    memmove(dst, src, n);
    return 0;
}
static __inline__ char *strtok_s(char *s, const char *delim, char **ctx) { return strtok_r(s, delim, ctx); }
#define sscanf_s                    sscanf
#define _sscanf_l(s, f, l, ...)     sscanf((s), (f), __VA_ARGS__)
#define _countof_unused             0

/* Wide CRT (wchar_t is 32-bit here: L"" and the C library agree; guest UTF-16 is WCHAR, uint16_t). */
static __inline__ errno_t wcsncpy_s(wchar_t *dst, size_t size, const wchar_t *src, size_t count)
{
    size_t n;
    if (!dst || !size) return EINVAL;
    n = src ? wcsnlen(src, count == _TRUNCATE ? size - 1 : count) : 0;
    if (n >= size) n = size - 1;
    wmemcpy(dst, src, n);
    dst[n] = 0;
    return 0;
}
static __inline__ errno_t wcscpy_s(wchar_t *dst, size_t size, const wchar_t *src) { return wcsncpy_s(dst, size, src, _TRUNCATE); }
static __inline__ errno_t wcscat_s(wchar_t *dst, size_t size, const wchar_t *src)
{
    size_t have = dst ? wcsnlen(dst, size) : size;
    if (have >= size) return EINVAL;
    return wcsncpy_s(dst + have, size - have, src, _TRUNCATE);
}
/* MSVC's wide printf reads %s and %c as wide (and %S, %hs as narrow); the C library reads %s as narrow. The wide
 * printf functions below rewrite the format to the C library's spelling first: %s/%ls/%ws -> %ls, %hs/%S -> %s,
 * likewise for c; %I64 -> %ll, %I32 -> nothing, %I -> %z. */
static __inline__ const wchar_t *ma2_wfmt(const wchar_t *f, wchar_t *out, size_t cap)
{
    const wchar_t *start = f;
    size_t o = 0;
    if (!f) return f;
    while (*f) {
        if (o + 4 >= cap) return start;   /* too long to rewrite: as written */
        if (*f != L'%') { out[o++] = *f++; continue; }
        out[o++] = *f++;
        if (*f == L'%') { out[o++] = *f++; continue; }
        while (*f && wcschr(L"-+ #0123456789.*", *f) && o + 4 < cap) out[o++] = *f++;
        {
            int narrow = -1;   /* -1: no s/c modifier seen */
            if (*f == L'h' && (f[1] == L's' || f[1] == L'c' || f[1] == L'S' || f[1] == L'C')) { narrow = 1; f++; }
            else if ((*f == L'l' || *f == L'w') && (f[1] == L's' || f[1] == L'c' || f[1] == L'S' || f[1] == L'C')) { narrow = 0; f++; }
            else if (*f == L'I' && f[1] == L'6' && f[2] == L'4') { out[o++] = L'l'; out[o++] = L'l'; f += 3; }
            else if (*f == L'I' && f[1] == L'3' && f[2] == L'2') { f += 3; }
            else if (*f == L'I') { out[o++] = L'z'; f++; }
            if (*f == L's' || *f == L'c' || *f == L'S' || *f == L'C') {
                int upper = *f == L'S' || *f == L'C';
                if (narrow < 0) narrow = upper;
                if (!narrow) out[o++] = L'l';
                out[o++] = (*f == L's' || *f == L'S') ? L's' : L'c';
                f++;
            }
        }
    }
    out[o] = 0;
    return out;
}
#define MA2_WFMT_CAP 1024
static __inline__ int vswprintf_s(wchar_t *dst, size_t size, const wchar_t *fmt, va_list ap)
{
    wchar_t f[MA2_WFMT_CAP];
    int n = vswprintf(dst, size, ma2_wfmt(fmt, f, MA2_WFMT_CAP), ap);
    if (n < 0 && dst && size) dst[0] = 0;
    return n;
}
static __inline__ int swprintf_s(wchar_t *dst, size_t size, const wchar_t *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vswprintf_s(dst, size, fmt, ap);
    va_end(ap);
    return n;
}
static __inline__ int _vsnwprintf_s(wchar_t *dst, size_t size, size_t count, const wchar_t *fmt, va_list ap)
{
    wchar_t f[MA2_WFMT_CAP];
    size_t lim = (count == _TRUNCATE || count >= size) ? size : count + 1;
    int n = vswprintf(dst, lim, ma2_wfmt(fmt, f, MA2_WFMT_CAP), ap);
    if (n < 0 && lim) dst[lim - 1] = 0;
    return n;
}
static __inline__ int _snwprintf_s(wchar_t *dst, size_t size, size_t count, const wchar_t *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = _vsnwprintf_s(dst, size, count, fmt, ap);
    va_end(ap);
    return n;
}
static __inline__ int ma2_vsnwprintf(wchar_t *dst, size_t count, const wchar_t *fmt, va_list ap)
{
    wchar_t f[MA2_WFMT_CAP];
    return vswprintf(dst, count, ma2_wfmt(fmt, f, MA2_WFMT_CAP), ap);
}
static __inline__ int ma2_snwprintf(wchar_t *dst, size_t count, const wchar_t *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = ma2_vsnwprintf(dst, count, fmt, ap);
    va_end(ap);
    return n;
}
#define _snwprintf                  ma2_snwprintf
#define _vsnwprintf                 ma2_vsnwprintf
#define _wtof(s)                    wcstod((s), NULL)
#define _wcslwr(s)                  ma2_wcslwr(s)
static __inline__ wchar_t *ma2_wcslwr(wchar_t *s) { for (wchar_t *p = s; p && *p; p++) *p = (wchar_t)towlower(*p); return s; }
static __inline__ wchar_t *wcstok_s(wchar_t *s, const wchar_t *d, wchar_t **ctx) { return wcstok(s, d, ctx); }

#ifdef __cplusplus
/* MSVC's C++ overloads that take the destination array's size from its type. */
template <size_t N> static inline errno_t strcpy_s(char (&d)[N], const char *s) { return strcpy_s(d, N, s); }
template <size_t N> static inline errno_t strcat_s(char (&d)[N], const char *s) { return strcat_s(d, N, s); }
template <size_t N> static inline errno_t strncpy_s(char (&d)[N], const char *s, size_t c) { return strncpy_s(d, N, s, c); }
template <size_t N> static inline errno_t strncat_s(char (&d)[N], const char *s, size_t c) { return strncat_s(d, N, s, c); }
template <size_t N> static inline int vsprintf_s(char (&d)[N], const char *f, va_list ap) { return vsprintf_s(d, N, f, ap); }
template <size_t N> static inline int sprintf_s(char (&d)[N], const char *f, ...)
{ va_list ap; va_start(ap, f); int n = vsprintf_s(d, N, f, ap); va_end(ap); return n; }
template <size_t N> static inline int _snprintf_s(char (&d)[N], size_t c, const char *f, ...)
{ va_list ap; va_start(ap, f); int n = _vsnprintf_s(d, N, c, f, ap); va_end(ap); return n; }
template <size_t N> static inline errno_t wcscpy_s(wchar_t (&d)[N], const wchar_t *s) { return wcscpy_s(d, N, s); }
template <size_t N> static inline errno_t wcscat_s(wchar_t (&d)[N], const wchar_t *s) { return wcscat_s(d, N, s); }
template <size_t N> static inline errno_t wcsncpy_s(wchar_t (&d)[N], const wchar_t *s, size_t c) { return wcsncpy_s(d, N, s, c); }
template <size_t N> static inline int vswprintf_s(wchar_t (&d)[N], const wchar_t *f, va_list ap) { return vswprintf_s(d, N, f, ap); }
template <size_t N> static inline int swprintf_s(wchar_t (&d)[N], const wchar_t *f, ...)
{ va_list ap; va_start(ap, f); int n = vswprintf_s(d, N, f, ap); va_end(ap); return n; }
template <size_t N> static inline int _snwprintf_s(wchar_t (&d)[N], size_t c, const wchar_t *f, ...)
{ va_list ap; va_start(ap, f); int n = _vsnwprintf_s(d, N, c, f, ap); va_end(ap); return n; }
#endif

/* ---- __try / __except --------------------------------------------------------------------------------------
 * MSVC's structured exception handling for a guarded block, on the vectored-exception dispatch of
 * win32_host_seh.c: a fault that no vectored handler takes, inside __try, returns to the block's __except with the
 * exception code (GetExceptionCode) and runs the handler when the filter says EXCEPTION_EXECUTE_HANDLER (one that
 * says otherwise is taken as handled: the faulting code cannot be resumed from here). Locals changed inside the
 * block and read in the handler need volatile, as with setjmp. A `break` or `continue` written directly in the
 * __try block (not inside a loop of its own) would end the block, not the loop around it. */
#include <setjmp.h>
typedef struct ma2_seh_frame { sigjmp_buf jb; struct ma2_seh_frame *prev; unsigned code; int once; } ma2_seh_frame;
#ifdef __cplusplus
extern "C" {
#endif
ma2_seh_frame *ma2_seh_push(ma2_seh_frame *f);
void ma2_seh_pop(ma2_seh_frame *f);
unsigned ma2_seh_code(void);
/* fn(arg) inside a guarded block: its result, or on_fault when it faults (for C++, where __try is libstdc++'s). */
int ma2_seh_call(int (*fn)(void *), void *arg, int on_fault);
#ifdef __cplusplus
}
#endif
#ifndef __cplusplus      /* C++: __try and __catch are libstdc++'s own macros (try, catch); C++ code calls ma2_seh_call */
#define __try \
    for (ma2_seh_frame ma2_seh_f_ __attribute__((cleanup(ma2_seh_pop))) = { .once = 1 }; ma2_seh_f_.once; \
         ma2_seh_f_.once = 0) \
        if (sigsetjmp(ma2_seh_push(&ma2_seh_f_)->jb, 1) == 0)
#define __except(filter) else if ((filter) || 1)
#define GetExceptionCode() ma2_seh_code()
#define _exception_code()  ma2_seh_code()
#endif

#ifndef __cplusplus
/* MSVC's <stdlib.h> defines these for C (NOMINMAX only affects <windows.h>'s). */
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#endif

/* ---- SAL annotations (<sal.h>): nothing to the compiler ----------------------------------------------------- */
#define _In_
#define _In_z_
#define _In_opt_
#define _In_opt_z_
#define _Inout_
#define _Inout_opt_
#define _Inout_z_
#define _Out_
#define _Out_opt_
#define _Outptr_
#define _Outptr_opt_
#define _Outptr_result_maybenull_
#define _Ret_maybenull_
#define _Ret_notnull_
#define _Check_return_
#define _Success_(x)
#define _Printf_format_string_
#define _Use_decl_annotations_
#define _Analysis_assume_(x)
#define _In_reads_(n)
#define _In_reads_opt_(n)
#define _In_reads_bytes_(n)
#define _In_reads_bytes_opt_(n)
#define _Out_writes_(n)
#define _Out_writes_opt_(n)
#define _Out_writes_z_(n)
#define _Out_writes_bytes_(n)
#define _Out_writes_bytes_opt_(n)
#define _Out_writes_to_(n, c)
#define _Inout_updates_(n)
#define _Inout_updates_bytes_(n)
#define _Field_size_(n)
#define _Field_size_bytes_(n)
#define _Field_size_opt_(n)
#define _Pre_
#define _Post_
#define _When_(c, a)

/* ---- Structured exception handling ------------------------------------------------------------------------- */
/* __try / __except / __finally have no GCC form. The few sites that use them are ported one by one (each says
 * what it guards); a stray one is a compile error rather than an unguarded fault. */

#endif /* !_WIN32 */
#endif /* MA2_MSVC_COMPAT_H */
