/* vkd3d-shader built natively, outside Wine and autotools (Linux, GCC/Clang). */
#define PACKAGE_NAME "vkd3d"
#define PACKAGE_STRING "vkd3d 2.2"
#define PACKAGE_VERSION "2.2"
#define HAVE_PTHREAD_H 1
#define HAVE_DLFCN_H 1
#define HAVE_GETTID 1
#define HAVE_STRTOF_L 1
#define HAVE_PTHREAD_SETNAME_NP_2 1
#define HAVE_BUILTIN_CLZ 1
#define HAVE_BUILTIN_CTZ 1
#define HAVE_BUILTIN_POPCOUNT 1
#define HAVE_BUILTIN_FFS 1
#define HAVE_BUILTIN_ADD_OVERFLOW 1
#define HAVE_SYNC_ADD_AND_FETCH 1
#define HAVE_SYNC_BOOL_COMPARE_AND_SWAP 1
#define HAVE_ATOMIC_EXCHANGE_N 1
#define HAVE_DECL_PROGRAM_INVOCATION_NAME 1
#ifndef E_ABORT
#define E_ABORT ((HRESULT)0x80004004)
#endif
#include <stddef.h>
#define CONTAINING_RECORD(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
/* Wine's windows.h min/max; a function-like macro, so C library names are safe. */
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
