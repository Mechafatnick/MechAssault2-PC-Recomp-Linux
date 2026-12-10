/* win32_host_sys.c -- the process, the system and the shell for the PC layer on Linux (win32_host.h).
 *
 * Modules are dlopen; the program's own file name is /proc/self/exe; processors and affinity are the scheduler's;
 * power is /sys/class/power_supply; the known folders are the XDG directories. What Linux has no counterpart for
 * (CPU sets, MMCSS, timer resolution) reports itself unavailable, and the Windows callers already take their
 * fallback for that. */
#define _GNU_SOURCE 1
#include <windows.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <link.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wctype.h>

extern DWORD w32_error_from_errno(int e);
extern char **environ;

/* ---- The program --------------------------------------------------------------------------------------------- */
static char s_exe[PATH_MAX];

static const char *exe_path(void)
{
    if (!s_exe[0]) {
        ssize_t n = readlink("/proc/self/exe", s_exe, sizeof s_exe - 1);
        s_exe[n > 0 ? n : 0] = 0;
    }
    return s_exe;
}

/* A module handle is what dlopen returned; NULL (the program) and the program's own handle are the executable. */
DWORD GetModuleFileNameA(HMODULE m, LPSTR out, DWORD count)
{
    const char *p = exe_path();
    char win[PATH_MAX + 8];
    Dl_info info;
    size_t n;
    if (m && m != GetModuleHandleA(NULL)) {
        struct link_map *lm = (struct link_map *)m;
        p = (lm && lm->l_name && lm->l_name[0]) ? lm->l_name : p;
        (void)info;
    }
    if (!w32_path_to_windows(p, win, sizeof win)) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return 0; }
    p = win;
    n = strlen(p);
    if (!out || !count) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    if (n >= count) { memcpy(out, p, count - 1); out[count - 1] = 0; SetLastError(ERROR_INSUFFICIENT_BUFFER); return count; }
    memcpy(out, p, n + 1);
    SetLastError(ERROR_SUCCESS);
    return (DWORD)n;
}

DWORD GetModuleFileNameW(HMODULE m, LPWSTR out, DWORD count)
{
    char utf8[PATH_MAX];
    wchar_t wide[PATH_MAX];
    size_t n;
    if (!GetModuleFileNameA(m, utf8, sizeof utf8)) return 0;
    n = (size_t)MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, PATH_MAX);
    n = n ? n - 1 : 0;
    if (!out || !count) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    if (n >= count) { wmemcpy(out, wide, count - 1); out[count - 1] = 0; SetLastError(ERROR_INSUFFICIENT_BUFFER); return count; }
    wmemcpy(out, wide, n + 1);
    SetLastError(ERROR_SUCCESS);
    return (DWORD)n;
}

HMODULE GetModuleHandleA(LPCSTR name)
{
    static void *self;
    if (!name) { if (!self) self = dlopen(NULL, RTLD_NOW); return (HMODULE)self; }
    return (HMODULE)dlopen(name, RTLD_NOW | RTLD_NOLOAD);
}

HMODULE GetModuleHandleW(LPCWSTR name)
{
    char utf8[PATH_MAX];
    if (!name) return GetModuleHandleA(NULL);
    WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof utf8, NULL, NULL);
    return GetModuleHandleA(utf8);
}

BOOL GetModuleHandleExA(DWORD flags, LPCSTR name, HMODULE *out)
{
    if (!out) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) {
        Dl_info info;
        if (!dladdr((const void *)name, &info)) { *out = NULL; SetLastError(ERROR_MOD_NOT_FOUND); return FALSE; }
        *out = (HMODULE)dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD);
        if (*out && (flags & GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT)) dlclose(*out);
        return *out != NULL;
    }
    *out = GetModuleHandleA(name);
    return *out != NULL;
}

BOOL GetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE *out)
{
    char utf8[PATH_MAX];
    if (flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) return GetModuleHandleExA(flags, (LPCSTR)name, out);
    if (name) WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof utf8, NULL, NULL);
    return GetModuleHandleExA(flags, name ? utf8 : NULL, out);
}

/* Windows DLLs have no Linux counterpart under their own names (powrprof.dll, dbghelp.dll, ...): the load fails and
 * the callers do without, as they do on a Windows that lacks the DLL. A Linux library name loads. */
/* The Windows libraries this port has a Linux counterpart for; any other DLL is not found (the Windows code's
 * fallback path then runs, as it does on a Windows that lacks the DLL). */
/* win32_host_window.c's, when it is linked in (a program without windows links only the file and system layer). */
extern int w32_ui_ensure(void) __attribute__((weak));

static const char *linux_library(const char *name)
{
    static const struct { const char *dll, *so; } map[] = {
        { "SDL3.dll", "libSDL3.so.0" },
        { "dxgi.dll", "libdxvk_dxgi.so.0" },      /* the sonames: lib/ beside the game holds those */
        { "d3d11.dll", "libdxvk_d3d11.so.0" },
    };
    const char *base = name, *s;
    size_t i, n = strlen(name);
    for (s = name; *s; s++) if (*s == '/' || *s == '\\') base = s + 1;
    for (i = 0; i < sizeof map / sizeof map[0]; i++) if (!strcasecmp(base, map[i].dll)) return map[i].so;
    if (n > 4 && !strcasecmp(name + n - 4, ".dll")) return NULL;
    return name;
}

HMODULE LoadLibraryA(LPCSTR name)
{
    void *h;
    const char *so;
    if (!name) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    so = linux_library(name);
    if (!so) { SetLastError(ERROR_MOD_NOT_FOUND); return NULL; }
    /* SDL3 is started on this layer's UI thread before anyone else uses it (win32_host_window.c). */
    if (!strncmp(so, "libSDL3", 7) && w32_ui_ensure) w32_ui_ensure();
    h = dlopen(so, RTLD_NOW | RTLD_LOCAL);
    if (!h) SetLastError(ERROR_MOD_NOT_FOUND);
    return (HMODULE)h;
}

HMODULE LoadLibraryW(LPCWSTR name)
{
    char utf8[PATH_MAX];
    if (!name) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof utf8, NULL, NULL);
    return LoadLibraryA(utf8);
}

HMODULE LoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) { (void)file; (void)flags; return LoadLibraryA(name); }
HMODULE LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) { (void)file; (void)flags; return LoadLibraryW(name); }

FARPROC GetProcAddress(HMODULE m, LPCSTR name)
{
    void *p;
    if (!m || !name || (uintptr_t)name < 0x10000) { SetLastError(ERROR_PROC_NOT_FOUND); return NULL; }
    p = dlsym(m, name);
    if (!p) SetLastError(ERROR_PROC_NOT_FOUND);
    return (FARPROC)p;
}

BOOL FreeLibrary(HMODULE m) { return m && dlclose(m) == 0; }

/* ---- The command line ---------------------------------------------------------------------------------------- */
static char *s_cmdline;
static wchar_t *s_cmdline_w;

static void read_cmdline(void)
{
    char buf[32768];
    size_t n = 0, i;
    int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    ssize_t r;
    if (fd >= 0) { while ((r = read(fd, buf + n, sizeof buf - 1 - n)) > 0) n += (size_t)r; close(fd); }
    /* NUL-separated arguments -> one line, each argument with spaces quoted. */
    s_cmdline = (char *)malloc(n * 3 + 4);
    {
        char *o = s_cmdline;
        size_t start = 0;
        for (i = 0; i <= n; i++) {
            if (i == n || buf[i] == 0) {
                if (i > start || i < n) {
                    int quote = memchr(buf + start, ' ', i - start) != NULL;
                    if (o != s_cmdline) *o++ = ' ';
                    if (quote) *o++ = '"';
                    memcpy(o, buf + start, i - start); o += i - start;
                    if (quote) *o++ = '"';
                }
                start = i + 1;
                if (i + 1 >= n) break;
            }
        }
        *o = 0;
    }
    s_cmdline_w = (wchar_t *)malloc((strlen(s_cmdline) + 1) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s_cmdline, -1, s_cmdline_w, (int)strlen(s_cmdline) + 1);
}

LPSTR GetCommandLineA(void) { if (!s_cmdline) read_cmdline(); return s_cmdline; }
LPWSTR GetCommandLineW(void) { if (!s_cmdline_w) read_cmdline(); return s_cmdline_w; }

/* The Windows rules, simplified: spaces separate, double quotes group, a backslash before a quote escapes it. */
LPWSTR *CommandLineToArgvW(LPCWSTR cmd, int *argc)
{
    size_t len = cmd ? wcslen(cmd) : 0, count = 0, i;
    wchar_t **argv, *store, *o;
    int quoted = 0, in_arg = 0;
    argv = (wchar_t **)malloc((len / 2 + 2) * sizeof(wchar_t *) + (len + 1) * sizeof(wchar_t) * 2);
    store = (wchar_t *)(argv + len / 2 + 2);
    o = store;
    for (i = 0; i <= len; i++) {
        wchar_t c = i < len ? cmd[i] : 0;
        if (!c || (!quoted && (c == L' ' || c == L'\t'))) {
            if (in_arg) { *o++ = 0; in_arg = 0; }
            if (!c) break;
            continue;
        }
        if (!in_arg) { argv[count++] = o; in_arg = 1; }
        if (c == L'\\' && i + 1 < len && cmd[i + 1] == L'"') { *o++ = L'"'; i++; continue; }
        if (c == L'"') { quoted = !quoted; continue; }
        *o++ = c;
    }
    argv[count] = NULL;
    if (argc) *argc = (int)count;
    return argv;
}

HLOCAL LocalFree(HLOCAL p) { free(p); return NULL; }
HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes) { return (flags & GMEM_ZEROINIT) ? calloc(1, bytes ? bytes : 1) : malloc(bytes ? bytes : 1); }
HGLOBAL GlobalFree(HGLOBAL p) { free(p); return NULL; }
LPVOID GlobalLock(HGLOBAL p) { return p; }
BOOL GlobalUnlock(HGLOBAL p) { (void)p; return TRUE; }

/* ---- The environment ----------------------------------------------------------------------------------------- */
DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR out, DWORD size)
{
    const char *v = name ? getenv(name) : NULL;
    size_t n;
    if (!v) { SetLastError(ERROR_ENVVAR_NOT_FOUND); return 0; }
    n = strlen(v);
    if (!out || size <= n) return (DWORD)(n + 1);
    memcpy(out, v, n + 1);
    return (DWORD)n;
}

DWORD GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD size)
{
    char n8[1024], v8[32768];
    wchar_t w[32768];
    size_t n;
    if (!name) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    WideCharToMultiByte(CP_UTF8, 0, name, -1, n8, sizeof n8, NULL, NULL);
    if (!GetEnvironmentVariableA(n8, v8, sizeof v8)) return 0;
    n = (size_t)MultiByteToWideChar(CP_UTF8, 0, v8, -1, w, 32768);
    n = n ? n - 1 : 0;
    if (!out || size <= n) return (DWORD)(n + 1);
    wmemcpy(out, w, n + 1);
    return (DWORD)n;
}

BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value)
{
    if (!name) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return (value ? setenv(name, value, 1) : unsetenv(name)) == 0;
}

BOOL SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value)
{
    char n8[1024], v8[32768];
    if (!name) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    WideCharToMultiByte(CP_UTF8, 0, name, -1, n8, sizeof n8, NULL, NULL);
    if (value) WideCharToMultiByte(CP_UTF8, 0, value, -1, v8, sizeof v8, NULL, NULL);
    return SetEnvironmentVariableA(n8, value ? v8 : NULL);
}

/* ---- Text ---------------------------------------------------------------------------------------------------- */
UINT GetACP(void) { return CP_UTF8; }
UINT GetOEMCP(void) { return CP_UTF8; }
BOOL IsDBCSLeadByteEx(UINT cp, BYTE c) { (void)cp; (void)c; return FALSE; }

BOOL GetStringTypeW(DWORD type, LPCWSTR s, int n, LPWORD out)
{
    int i;
    if (type != CT_CTYPE1 || !s || !out) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (n < 0) n = (int)wcslen(s) + 1;
    for (i = 0; i < n; i++) {
        wint_t c = (wint_t)s[i];
        WORD t = 0;
        if (iswupper(c)) t |= C1_UPPER;
        if (iswlower(c)) t |= C1_LOWER;
        if (iswdigit(c)) t |= C1_DIGIT;
        if (iswspace(c)) t |= C1_SPACE;
        if (iswpunct(c)) t |= C1_PUNCT;
        if (iswcntrl(c)) t |= C1_CNTRL;
        if (c == L' ' || c == L'\t') t |= C1_BLANK;
        if (iswxdigit(c)) t |= C1_XDIGIT;
        if (iswalpha(c)) t |= C1_ALPHA;
        out[i] = t;
    }
    return TRUE;
}

LPWSTR CharUpperW(LPWSTR s)
{
    if ((uintptr_t)s < 0x10000) return (LPWSTR)(uintptr_t)towupper((wint_t)(uintptr_t)s);
    for (wchar_t *p = s; *p; p++) *p = (wchar_t)towupper((wint_t)*p);
    return s;
}

LPWSTR CharLowerW(LPWSTR s)
{
    if ((uintptr_t)s < 0x10000) return (LPWSTR)(uintptr_t)towlower((wint_t)(uintptr_t)s);
    for (wchar_t *p = s; *p; p++) *p = (wchar_t)towlower((wint_t)*p);
    return s;
}

BOOL IsTextUnicode(const VOID *buf, int size, LPINT result)
{
    const unsigned char *b = (const unsigned char *)buf;
    BOOL u = size >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (size >= 4 && b[1] == 0 && b[3] == 0));
    if (result) *result = u;
    return u;
}

/* ---- Processes and threads ----------------------------------------------------------------------------------- */
DWORD GetProcessId(HANDLE p)
{
    if (!p || p == GetCurrentProcess()) return (DWORD)getpid();
    return (DWORD)(uintptr_t)p;
}

DWORD GetThreadId(HANDLE t) { (void)t; return GetCurrentThreadId(); }

static FILETIME ft_from_timeval(struct timeval tv)
{
    uint64_t v = (uint64_t)tv.tv_sec * 10000000ULL + (uint64_t)tv.tv_usec * 10ULL;
    FILETIME ft = { (DWORD)v, (DWORD)(v >> 32) };
    return ft;
}

BOOL GetProcessTimes(HANDLE p, LPFILETIME created, LPFILETIME exited, LPFILETIME kernel, LPFILETIME user)
{
    struct rusage ru;
    (void)p;
    if (getrusage(RUSAGE_SELF, &ru) != 0) return FALSE;
    if (created) GetSystemTimeAsFileTime(created);
    if (exited) memset(exited, 0, sizeof *exited);
    if (kernel) *kernel = ft_from_timeval(ru.ru_stime);
    if (user) *user = ft_from_timeval(ru.ru_utime);
    return TRUE;
}

BOOL GetThreadTimes(HANDLE t, LPFILETIME created, LPFILETIME exited, LPFILETIME kernel, LPFILETIME user)
{
    struct rusage ru;
    (void)t;   /* the calling thread's; other threads' times are not kept */
    if (getrusage(RUSAGE_THREAD, &ru) != 0) return FALSE;
    if (created) memset(created, 0, sizeof *created);
    if (exited) memset(exited, 0, sizeof *exited);
    if (kernel) *kernel = ft_from_timeval(ru.ru_stime);
    if (user) *user = ft_from_timeval(ru.ru_utime);
    return TRUE;
}

BOOL QueryThreadCycleTime(HANDLE t, PULONG64 cycles)
{
    struct timespec ts;
    (void)t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    *cycles = (ULONG64)ts.tv_sec * 1000000000ULL + (ULONG64)ts.tv_nsec;   /* nanoseconds stand for cycles */
    return TRUE;
}

BOOL QueryIdleProcessorCycleTime(PULONG size, PULONG64 cycles)
{
    (void)size; (void)cycles;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL SetThreadPriorityBoost(HANDLE t, BOOL disable) { (void)t; (void)disable; return TRUE; }
BOOL SetPriorityClass(HANDLE p, DWORD cls) { (void)p; (void)cls; return TRUE; }
DWORD GetPriorityClass(HANDLE p) { (void)p; return NORMAL_PRIORITY_CLASS; }

HANDLE OpenThread(DWORD access, BOOL inherit, DWORD id)
{
    (void)access; (void)inherit; (void)id;
    SetLastError(ERROR_NOT_SUPPORTED);   /* another thread's context and suspension: diagnostics only */
    return NULL;
}

HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD id)
{
    (void)access; (void)inherit;
    if (kill((pid_t)id, 0) != 0) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    return (HANDLE)(uintptr_t)id;     /* a pid; GetExitCodeProcess and WaitForSingleObject below take it */
}

BOOL GetExitCodeProcess(HANDLE p, LPDWORD code)
{
    int status = 0;
    pid_t pid = (pid_t)(uintptr_t)p, r;
    if (!code) return FALSE;
    r = waitpid(pid, &status, WNOHANG);
    if (r == 0 || (r < 0 && errno == ECHILD && kill(pid, 0) == 0)) { *code = STILL_ACTIVE; return TRUE; }
    *code = (r > 0 && WIFEXITED(status)) ? (DWORD)WEXITSTATUS(status) : 1u;
    return TRUE;
}


BOOL QueryFullProcessImageNameW(HANDLE p, DWORD flags, LPWSTR out, PDWORD size)
{
    char link[64], target[PATH_MAX];
    wchar_t wide[PATH_MAX];
    ssize_t n;
    size_t w;
    (void)flags;
    snprintf(link, sizeof link, "/proc/%d/exe", (int)GetProcessId(p));
    n = readlink(link, target, sizeof target - 1);
    if (n <= 0) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    target[n] = 0;
    w = w32_path_to_wide(target, wide, PATH_MAX);
    if (!size || *size <= w) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    wmemcpy(out, wide, w + 1);
    *size = (DWORD)w;
    return TRUE;
}

VOID FatalExit(int code) { _exit(code); }

/* Another program: posix_spawn of the command line's first argument. The handle is the pid. */
BOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit,
                    DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi)
{
    int argc = 0, i;
    wchar_t **wargv = CommandLineToArgvW(cmd ? cmd : app, &argc);
    char **argv = (char **)calloc((size_t)argc + 1, sizeof(char *)), exe[PATH_MAX];
    posix_spawn_file_actions_t fa;
    pid_t pid;
    int rc;
    (void)pa; (void)ta; (void)inherit; (void)flags; (void)env; (void)si;
    for (i = 0; i < argc; i++) {
        char buf[PATH_MAX];
        WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, buf, sizeof buf, NULL, NULL);
        argv[i] = strdup(buf);
    }
    if (app) w32_path_resolve_w(app, exe, sizeof exe);
    else if (argc) w32_path_resolve(argv[0], exe, sizeof exe);
    else { free(argv); LocalFree(wargv); SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    posix_spawn_file_actions_init(&fa);
    if (dir) {
        char d[PATH_MAX];
        if (w32_path_resolve_w(dir, d, sizeof d)) posix_spawn_file_actions_addchdir_np(&fa, d);
    }
    rc = posix_spawn(&pid, exe, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    for (i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    LocalFree(wargv);
    if (rc != 0) { SetLastError(w32_error_from_errno(rc)); return FALSE; }
    if (pi) {
        pi->hProcess = (HANDLE)(uintptr_t)pid;
        pi->hThread = NULL;
        pi->dwProcessId = (DWORD)pid;
        pi->dwThreadId = 0;
    }
    return TRUE;
}

/* Named pipes: the crash report hand-off. Not on Linux yet; the callers report the pipe unavailable. */
HANDLE CreateNamedPipeW(LPCWSTR name, DWORD open, DWORD mode, DWORD instances, DWORD out_size, DWORD in_size,
                        DWORD timeout, LPSECURITY_ATTRIBUTES sa)
{
    (void)name; (void)open; (void)mode; (void)instances; (void)out_size; (void)in_size; (void)timeout; (void)sa;
    SetLastError(ERROR_NOT_SUPPORTED);
    return INVALID_HANDLE_VALUE;
}
BOOL ConnectNamedPipe(HANDLE h, LPOVERLAPPED o) { (void)h; (void)o; SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
BOOL DisconnectNamedPipe(HANDLE h) { (void)h; return FALSE; }

BOOL PeekNamedPipe(HANDLE h, LPVOID buf, DWORD size, LPDWORD read_, LPDWORD avail, LPDWORD left)
{
    int fd = w32_handle_fd(h), n = 0;
    (void)buf; (void)size;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (ioctl(fd, FIONREAD, &n) != 0) return FALSE;
    if (read_) *read_ = 0;
    if (avail) *avail = (DWORD)n;
    if (left) *left = 0;
    return TRUE;
}

BOOL CreatePipe(PHANDLE rd, PHANDLE wr, LPSECURITY_ATTRIBUTES sa, DWORD size)
{
    int fds[2];
    (void)sa; (void)size;
    if (pipe2(fds, O_CLOEXEC) != 0) { SetLastError(w32_error_from_errno(errno)); return FALSE; }
    *rd = w32_open_handle(fds[0], NULL);
    *wr = w32_open_handle(fds[1], NULL);
    return TRUE;
}

/* ---- Standard handles and the console ------------------------------------------------------------------------
 * A descriptor's HANDLE wraps the descriptor itself, one per descriptor, so the C runtime's view (_get_osfhandle) and
 * the standard handles agree. SetStdHandle changes what GetStdHandle returns, as on Windows, not descriptor 0-2. */
static HANDLE s_fd_handle[256];
static pthread_mutex_t s_fd_lock = PTHREAD_MUTEX_INITIALIZER;
static HANDLE s_std[3];
static pthread_once_t s_std_once = PTHREAD_ONCE_INIT;

intptr_t _get_osfhandle(int fd)
{
    HANDLE h;
    if (fd < 0 || fd >= 256 || fcntl(fd, F_GETFD) < 0) { errno = EBADF; return (intptr_t)INVALID_HANDLE_VALUE; }
    pthread_mutex_lock(&s_fd_lock);
    if (!s_fd_handle[fd]) s_fd_handle[fd] = w32_open_handle(fd, NULL);
    h = s_fd_handle[fd];
    pthread_mutex_unlock(&s_fd_lock);
    return (intptr_t)h;
}

int _open_osfhandle(intptr_t handle, int flags)
{
    int fd = w32_handle_fd((HANDLE)handle), copy;
    (void)flags;
    if (fd < 0) { errno = EBADF; return -1; }
    copy = dup(fd);
    if (copy >= 0) CloseHandle((HANDLE)handle);   /* the descriptor owns it now */
    return copy;
}

static void std_init(void)
{
    s_std[0] = (HANDLE)_get_osfhandle(0);
    s_std[1] = (HANDLE)_get_osfhandle(1);
    s_std[2] = (HANDLE)_get_osfhandle(2);
}

HANDLE GetStdHandle(DWORD which)
{
    pthread_once(&s_std_once, std_init);
    if (which == STD_INPUT_HANDLE) return s_std[0];
    if (which == STD_OUTPUT_HANDLE) return s_std[1];
    if (which == STD_ERROR_HANDLE) return s_std[2];
    SetLastError(ERROR_INVALID_PARAMETER);
    return INVALID_HANDLE_VALUE;
}

BOOL SetStdHandle(DWORD which, HANDLE h)
{
    int i = which == STD_INPUT_HANDLE ? 0 : which == STD_OUTPUT_HANDLE ? 1 : which == STD_ERROR_HANDLE ? 2 : -1;
    pthread_once(&s_std_once, std_init);
    if (i < 0) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    s_std[i] = h;
    return TRUE;
}

/* The terminal the game was started from is its console already. */
BOOL AllocConsole(void) { return TRUE; }
BOOL AttachConsole(DWORD pid) { (void)pid; return isatty(2); }
BOOL FreeConsole(void) { return TRUE; }
HWND GetConsoleWindow(void) { return NULL; }

/* ---- Processors ---------------------------------------------------------------------------------------------- */
static int cpu_count_set(cpu_set_t *set)
{
    return CPU_COUNT(set);
}

DWORD GetActiveProcessorCount(WORD group)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    (void)group;
    return n > 0 ? (DWORD)n : 1;
}

WORD GetActiveProcessorGroupCount(void) { return 1; }

DWORD GetCurrentProcessorNumber(void) { int c = sched_getcpu(); return c >= 0 ? (DWORD)c : 0; }

VOID GetCurrentProcessorNumberEx(PPROCESSOR_NUMBER n)
{
    int c = sched_getcpu();
    n->Group = (WORD)(c >= 0 ? c / 64 : 0);
    n->Number = (BYTE)(c >= 0 ? c % 64 : 0);
    n->Reserved = 0;
}

/* Masks cover the first 64 processors, as a Windows group does. */
static DWORD_PTR mask_of(const cpu_set_t *set)
{
    DWORD_PTR m = 0;
    for (int i = 0; i < 64 && i < CPU_SETSIZE; i++) if (CPU_ISSET(i, set)) m |= (DWORD_PTR)1 << i;
    return m;
}

static void set_of(DWORD_PTR m, cpu_set_t *set)
{
    CPU_ZERO(set);
    for (int i = 0; i < 64; i++) if (m & ((DWORD_PTR)1 << i)) CPU_SET(i, set);
}

BOOL GetProcessAffinityMask(HANDLE p, PDWORD_PTR process, PDWORD_PTR system)
{
    cpu_set_t set;
    DWORD n = GetActiveProcessorCount(0);
    (void)p;
    if (sched_getaffinity(0, sizeof set, &set) != 0) return FALSE;
    if (process) *process = mask_of(&set);
    if (system) *system = n >= 64 ? ~(DWORD_PTR)0 : (((DWORD_PTR)1 << n) - 1);
    (void)cpu_count_set;
    return TRUE;
}

BOOL SetProcessAffinityMask(HANDLE p, DWORD_PTR mask)
{
    cpu_set_t set;
    (void)p;
    set_of(mask, &set);
    return sched_setaffinity(0, sizeof set, &set) == 0;
}

/* A thread handle here is the platform layer's; only the calling thread's affinity is set (the toolkit's threads
 * set their own as they start). */
DWORD_PTR SetThreadAffinityMask(HANDLE t, DWORD_PTR mask)
{
    cpu_set_t set, old;
    (void)t;
    if (pthread_getaffinity_np(pthread_self(), sizeof old, &old) != 0) return 0;
    set_of(mask, &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof set, &set) != 0) return 0;
    return mask_of(&old);
}

BOOL GetProcessGroupAffinity(HANDLE p, PUSHORT count, PUSHORT groups)
{
    (void)p;
    if (!count) return FALSE;
    if (*count < 1) { *count = 1; SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    *count = 1;
    if (groups) groups[0] = 0;
    return TRUE;
}

BOOL SetThreadGroupAffinity(HANDLE t, const GROUP_AFFINITY *a, PGROUP_AFFINITY prev)
{
    DWORD_PTR old = SetThreadAffinityMask(t, a->Mask);
    if (prev) { memset(prev, 0, sizeof *prev); prev->Mask = old; }
    return old != 0;
}

BOOL GetThreadGroupAffinity(HANDLE t, PGROUP_AFFINITY a)
{
    cpu_set_t set;
    (void)t;
    if (pthread_getaffinity_np(pthread_self(), sizeof set, &set) != 0) return FALSE;
    memset(a, 0, sizeof *a);
    a->Mask = mask_of(&set);
    return TRUE;
}

DWORD SetThreadIdealProcessor(HANDLE t, DWORD n) { (void)t; (void)n; return 0; }
BOOL SetThreadIdealProcessorEx(HANDLE t, PPROCESSOR_NUMBER ideal, PPROCESSOR_NUMBER prev)
{
    (void)t; (void)ideal;
    if (prev) memset(prev, 0, sizeof *prev);
    return TRUE;
}

BOOL GetLogicalProcessorInformationEx(LOGICAL_PROCESSOR_RELATIONSHIP rel,
                                      PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX buf, PDWORD length)
{
    (void)rel; (void)buf; (void)length;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL GetSystemCpuSetInformation(PSYSTEM_CPU_SET_INFORMATION info, ULONG length, PULONG returned, HANDLE process,
                                ULONG flags)
{
    (void)info; (void)length; (void)process; (void)flags;
    if (returned) *returned = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL SetThreadSelectedCpuSets(HANDLE t, const ULONG *ids, ULONG count) { (void)t; (void)ids; (void)count; return FALSE; }
BOOL SetProcessDefaultCpuSets(HANDLE p, const ULONG *ids, ULONG count) { (void)p; (void)ids; (void)count; return FALSE; }

VOID GetSystemInfo(LPSYSTEM_INFO si)
{
    memset(si, 0, sizeof *si);
    si->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
    si->dwPageSize = (DWORD)sysconf(_SC_PAGESIZE);
    si->lpMinimumApplicationAddress = (LPVOID)(uintptr_t)0x10000;
    si->lpMaximumApplicationAddress = (LPVOID)(uintptr_t)0x7FFFFFFEFFFFull;
    si->dwNumberOfProcessors = GetActiveProcessorCount(0);
    si->dwActiveProcessorMask = si->dwNumberOfProcessors >= 64 ? ~(DWORD_PTR)0
                                : (((DWORD_PTR)1 << si->dwNumberOfProcessors) - 1);
    si->dwAllocationGranularity = 65536;
    si->wProcessorLevel = 6;
}

VOID GetNativeSystemInfo(LPSYSTEM_INFO si) { GetSystemInfo(si); }

/* ---- Power --------------------------------------------------------------------------------------------------- */
static int read_sys(const char *path, char *out, size_t size)
{
    FILE *f = fopen(path, "r");
    size_t n;
    if (!f) return 0;
    n = fread(out, 1, size - 1, f);
    fclose(f);
    while (n && (out[n - 1] == '\n' || out[n - 1] == ' ')) n--;
    out[n] = 0;
    return n > 0;
}

BOOL GetSystemPowerStatus(LPSYSTEM_POWER_STATUS s)
{
    DIR *d = opendir("/sys/class/power_supply");
    struct dirent *e;
    int battery = 0, ac = -1, percent = -1;
    memset(s, 0, sizeof *s);
    if (d) {
        while ((e = readdir(d)) != NULL) {
            char path[512], v[64];
            if (e->d_name[0] == '.') continue;
            snprintf(path, sizeof path, "/sys/class/power_supply/%s/type", e->d_name);
            if (!read_sys(path, v, sizeof v)) continue;
            if (!strcmp(v, "Battery")) {
                battery = 1;
                snprintf(path, sizeof path, "/sys/class/power_supply/%s/capacity", e->d_name);
                if (read_sys(path, v, sizeof v)) percent = atoi(v);
            } else if (!strcmp(v, "Mains")) {
                snprintf(path, sizeof path, "/sys/class/power_supply/%s/online", e->d_name);
                if (read_sys(path, v, sizeof v)) ac = atoi(v) ? 1 : (ac == 1 ? 1 : 0);
            }
        }
        closedir(d);
    }
    s->ACLineStatus = (BYTE)(ac < 0 ? (battery ? 255 : 1) : ac);
    s->BatteryFlag = (BYTE)(battery ? 0 : 128);                  /* 128: no system battery */
    s->BatteryLifePercent = (BYTE)(percent < 0 ? 255 : percent);
    s->BatteryLifeTime = s->BatteryFullLifeTime = 0xFFFFFFFFu;
    return TRUE;
}

BOOL SetProcessInformation(HANDLE p, PROCESS_INFORMATION_CLASS cls, LPVOID info, DWORD size)
{
    (void)p; (void)cls; (void)info; (void)size;
    return TRUE;   /* power throttling: the Linux scheduler decides */
}

BOOL SetThreadInformation(HANDLE t, THREAD_INFORMATION_CLASS cls, LPVOID info, DWORD size)
{
    (void)t; (void)cls; (void)info; (void)size;
    return TRUE;
}

UINT timeBeginPeriod(UINT ms) { (void)ms; return TIMERR_NOERROR; }
UINT timeEndPeriod(UINT ms) { (void)ms; return TIMERR_NOERROR; }
DWORD timeGetTime(void) { return (DWORD)GetTickCount64(); }

HANDLE AvSetMmThreadCharacteristicsW(LPCWSTR task, LPDWORD index) { (void)task; if (index) *index = 0; return (HANDLE)1; }
BOOL AvSetMmThreadPriority(HANDLE h, AVRT_PRIORITY p) { (void)h; (void)p; return TRUE; }
BOOL AvRevertMmThreadCharacteristics(HANDLE h) { (void)h; return TRUE; }

/* ---- Known folders ------------------------------------------------------------------------------------------- */
const GUID FOLDERID_LocalAppData     = { 0xF1B32785, 0x6FBA, 0x4FCF, { 0x9D, 0x55, 0x7B, 0x8E, 0x7F, 0x15, 0x70, 0x91 } };
const GUID FOLDERID_RoamingAppData   = { 0x3EB685DB, 0x65F9, 0x4CF6, { 0xA0, 0x3A, 0xE3, 0xEF, 0x65, 0x72, 0x9F, 0x3D } };
const GUID FOLDERID_Documents        = { 0xFDD39AD0, 0x238F, 0x46AF, { 0xAD, 0xB4, 0x6C, 0x85, 0x48, 0x03, 0x69, 0xC7 } };
const GUID FOLDERID_Desktop          = { 0xB4BFCC3A, 0xDB2C, 0x424C, { 0xB0, 0x29, 0x7F, 0xE9, 0x9A, 0x87, 0xC6, 0x41 } };
const GUID FOLDERID_Downloads        = { 0x374DE290, 0x123F, 0x4565, { 0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B } };
const GUID FOLDERID_Profile          = { 0x5E6C858F, 0x0E22, 0x4760, { 0x9A, 0xFE, 0xEA, 0x33, 0x17, 0xB6, 0x71, 0x73 } };
const GUID FOLDERID_SavedGames       = { 0x4C5C32FF, 0xBB9D, 0x43B0, { 0xB5, 0xB4, 0x2D, 0x72, 0xE5, 0x4E, 0xAA, 0xA4 } };
const GUID FOLDERID_Programs         = { 0xA77F5D77, 0x2E2B, 0x44C3, { 0xA6, 0xA2, 0xAB, 0xA6, 0x01, 0x05, 0x4A, 0x51 } };
const GUID FOLDERID_ProgramData      = { 0x62AB5D82, 0xFDC1, 0x4DC3, { 0xA9, 0xDD, 0x07, 0x0D, 0x1D, 0x49, 0x5D, 0x97 } };
const GUID FOLDERID_LocalAppDataLow  = { 0xA520A1A4, 0x1780, 0x4FF6, { 0xBD, 0x18, 0x16, 0x73, 0x43, 0xC5, 0xAF, 0x16 } };

static const char *home_dir(void)
{
    const char *h = getenv("HOME");
    return (h && *h) ? h : "/tmp";
}

/* An XDG base directory (env, else home + fallback). */
static void xdg_base(const char *env, const char *fallback, char *out, size_t size)
{
    const char *v = getenv(env);
    if (v && v[0] == '/') snprintf(out, size, "%s", v);
    else snprintf(out, size, "%s/%s", home_dir(), fallback);
}

/* A user directory from user-dirs.dirs (XDG_DOCUMENTS_DIR="$HOME/Documents"), else home + fallback. */
static void xdg_user_dir(const char *key, const char *fallback, char *out, size_t size)
{
    char cfg[PATH_MAX], line[1024];
    FILE *f;
    xdg_base("XDG_CONFIG_HOME", ".config", cfg, sizeof cfg);
    strncat(cfg, "/user-dirs.dirs", sizeof cfg - strlen(cfg) - 1);
    snprintf(out, size, "%s/%s", home_dir(), fallback);
    if (!(f = fopen(cfg, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        size_t kl = strlen(key);
        char *v, *e;
        if (strncmp(line, key, kl) || line[kl] != '=') continue;
        v = line + kl + 1;
        if (*v == '"') v++;
        e = strchr(v, '"');
        if (e) *e = 0;
        if (!strncmp(v, "$HOME", 5)) snprintf(out, size, "%s%s", home_dir(), v + 5);
        else if (v[0] == '/') snprintf(out, size, "%s", v);
        break;
    }
    fclose(f);
}

static int known_folder(const GUID *id, char *out, size_t size)
{
    if (!memcmp(id, &FOLDERID_LocalAppData, sizeof *id) || !memcmp(id, &FOLDERID_LocalAppDataLow, sizeof *id))
        xdg_base("XDG_DATA_HOME", ".local/share", out, size);
    else if (!memcmp(id, &FOLDERID_RoamingAppData, sizeof *id) || !memcmp(id, &FOLDERID_ProgramData, sizeof *id))
        xdg_base("XDG_CONFIG_HOME", ".config", out, size);
    else if (!memcmp(id, &FOLDERID_Documents, sizeof *id)) xdg_user_dir("XDG_DOCUMENTS_DIR", "Documents", out, size);
    else if (!memcmp(id, &FOLDERID_Desktop, sizeof *id)) xdg_user_dir("XDG_DESKTOP_DIR", "Desktop", out, size);
    else if (!memcmp(id, &FOLDERID_Downloads, sizeof *id)) xdg_user_dir("XDG_DOWNLOAD_DIR", "Downloads", out, size);
    else if (!memcmp(id, &FOLDERID_SavedGames, sizeof *id)) xdg_base("XDG_DATA_HOME", ".local/share", out, size);
    else if (!memcmp(id, &FOLDERID_Programs, sizeof *id)) xdg_base("XDG_DATA_HOME", ".local/share/applications", out, size);
    else if (!memcmp(id, &FOLDERID_Profile, sizeof *id)) snprintf(out, size, "%s", home_dir());
    else return 0;
    return 1;
}

/* The Windows code reads %LOCALAPPDATA%, %APPDATA%, %USERPROFILE% and %TEMP% straight from the environment (settings,
 * saves, logs, crash folders). Each one that is not set gets the XDG folder Windows' folder stands for, in the Windows
 * form the code appends "\MechAssault2" to; w32_path_resolve takes it back. Set before main(), so every thread sees it. */
__attribute__((constructor)) static void windows_environment(void)
{
    static const struct { const char *name, *xdg, *fallback; } vars[] = {
        { "LOCALAPPDATA", "XDG_DATA_HOME", ".local/share" },
        { "APPDATA", "XDG_CONFIG_HOME", ".config" },
    };
    char p[PATH_MAX], w[PATH_MAX];
    for (size_t i = 0; i < sizeof vars / sizeof vars[0]; i++) {
        if (getenv(vars[i].name)) continue;
        xdg_base(vars[i].xdg, vars[i].fallback, p, sizeof p);
        if (w32_path_to_windows(p, w, sizeof w)) setenv(vars[i].name, w, 0);
    }
    if (!getenv("USERPROFILE") && w32_path_to_windows(home_dir(), w, sizeof w)) setenv("USERPROFILE", w, 0);
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);          /* (DXVK reads it at its first call, before any window exists) */
    if (!getenv("TEMP") || !getenv("TMP")) {
        const char *t = getenv("TMPDIR");
        if (w32_path_to_windows(t && t[0] == '/' ? t : "/tmp", w, sizeof w)) { setenv("TEMP", w, 0); setenv("TMP", w, 0); }
    }
}

static void make_dirs(const char *path)
{
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}

HRESULT SHGetKnownFolderPath(REFKNOWNFOLDERID id, DWORD flags, HANDLE token, PWSTR *out)
{
    char path[PATH_MAX];
    size_t n;
    (void)token;
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!id || !known_folder(id, path, sizeof path)) return E_FAIL;
    if (flags & KF_FLAG_CREATE) make_dirs(path);
    n = strlen(path) + 3;                          /* (+2: the Windows form's "Z:") */
    *out = (PWSTR)CoTaskMemAlloc(n * sizeof(WCHAR));
    if (!*out) return E_OUTOFMEMORY;
    w32_path_to_wide(path, *out, n);
    return S_OK;
}

HRESULT SHGetFolderPathW(HWND w, int csidl, HANDLE token, DWORD flags, LPWSTR out)
{
    char path[PATH_MAX];
    const GUID *id = (csidl & 0xFF) == CSIDL_LOCAL_APPDATA ? &FOLDERID_LocalAppData
                   : (csidl & 0xFF) == CSIDL_APPDATA ? &FOLDERID_RoamingAppData
                   : (csidl & 0xFF) == CSIDL_PERSONAL ? &FOLDERID_Documents : NULL;
    (void)w; (void)token; (void)flags;
    if (!id || !known_folder(id, path, sizeof path)) return E_FAIL;
    if (csidl & CSIDL_FLAG_CREATE) make_dirs(path);
    w32_path_to_wide(path, out, MAX_PATH);
    return S_OK;
}

HRESULT SHGetFolderPathA(HWND w, int csidl, HANDLE token, DWORD flags, LPSTR out)
{
    wchar_t wide[MAX_PATH];
    HRESULT hr = SHGetFolderPathW(w, csidl, token, flags, wide);
    if (SUCCEEDED(hr)) WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, MAX_PATH, NULL, NULL);
    return hr;
}

VOID CoTaskMemFree(LPVOID p) { free(p); }
LPVOID CoTaskMemAlloc(SIZE_T n) { return malloc(n); }
HRESULT CoInitializeEx(LPVOID reserved, DWORD flags) { (void)reserved; (void)flags; return S_OK; }
HRESULT CoInitialize(LPVOID reserved) { (void)reserved; return S_OK; }
VOID CoUninitialize(void) {}

/* COM classes (the audio endpoint's volume, the shell's link maker): none here. */
HRESULT CoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID iid, LPVOID *out)
{
    (void)clsid; (void)outer; (void)ctx; (void)iid;
    if (out) *out = NULL;
    return (HRESULT)0x80040154;   /* REGDB_E_CLASSNOTREG */
}

/* ---- The shell ----------------------------------------------------------------------------------------------- */
/* "open" of a URL, folder or document: xdg-open, detached. */
HINSTANCE ShellExecuteA(HWND w, LPCSTR op, LPCSTR file, LPCSTR params, LPCSTR dir, INT show)
{
    char target[PATH_MAX];
    char *argv[4];
    pid_t pid;
    (void)w; (void)op; (void)params; (void)dir; (void)show;
    if (!file) return (HINSTANCE)(intptr_t)2;
    if (strstr(file, "://")) snprintf(target, sizeof target, "%s", file);
    else w32_path_resolve(file, target, sizeof target);
    argv[0] = (char *)"xdg-open"; argv[1] = target; argv[2] = NULL;
    if (posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ) != 0) return (HINSTANCE)(intptr_t)2;
    return (HINSTANCE)(intptr_t)33;   /* > 32: success */
}

HINSTANCE ShellExecuteW(HWND w, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, INT show)
{
    char f[PATH_MAX];
    (void)op; (void)params; (void)dir;
    if (!file) return (HINSTANCE)(intptr_t)2;
    WideCharToMultiByte(CP_UTF8, 0, file, -1, f, sizeof f, NULL, NULL);
    return ShellExecuteA(w, NULL, f, NULL, NULL, show);
}

UINT GetWindowsDirectoryA(LPSTR out, UINT size) { if (size < 2) return 2; strcpy(out, "/"); return 1; }
UINT GetSystemDirectoryW(LPWSTR out, UINT size) { if (size < 2) return 2; out[0] = L'/'; out[1] = 0; return 1; }

/* ---- Debugging ----------------------------------------------------------------------------------------------- */


/* ---- bcrypt: SHA-256 --------------------------------------------------------------------------------------------- */
typedef struct { uint32_t h[8]; uint64_t bytes; uint8_t buf[64]; size_t n; } Sha256;

static const uint32_t k_sha256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha256_block(Sha256 *s, const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h;
    int i;
    for (i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) + ((e & f) ^ (~e & g)) + k_sha256[i] + w[i];
        uint32_t t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
#undef ROR32

LONG BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *alg, LPCWSTR id, LPCWSTR impl, ULONG flags)
{
    (void)impl; (void)flags;
    if (!alg || !id || wcscmp(id, BCRYPT_SHA256_ALGORITHM)) return (LONG)0xC00000BBL;   /* STATUS_NOT_SUPPORTED */
    *alg = (BCRYPT_ALG_HANDLE)(uintptr_t)256;
    return 0;
}
LONG BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE alg, ULONG flags) { (void)alg; (void)flags; return 0; }

LONG BCryptCreateHash(BCRYPT_ALG_HANDLE alg, BCRYPT_HASH_HANDLE *hash, PUCHAR object, ULONG object_size,
                      PUCHAR secret, ULONG secret_size, ULONG flags)
{
    static const uint32_t iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    Sha256 *s;
    (void)object; (void)object_size; (void)flags;
    if (!alg || !hash || secret || secret_size) return (LONG)0xC000000DL;   /* STATUS_INVALID_PARAMETER */
    s = (Sha256 *)calloc(1, sizeof *s);
    if (!s) return (LONG)0xC0000017L;                                      /* STATUS_NO_MEMORY */
    memcpy(s->h, iv, sizeof iv);
    *hash = s;
    return 0;
}

LONG BCryptHashData(BCRYPT_HASH_HANDLE hash, PUCHAR data, ULONG size, ULONG flags)
{
    Sha256 *s = (Sha256 *)hash;
    (void)flags;
    if (!s) return (LONG)0xC0000008L;
    s->bytes += size;
    while (size) {
        size_t take = 64 - s->n < size ? 64 - s->n : size;
        memcpy(s->buf + s->n, data, take);
        s->n += take; data += take; size -= (ULONG)take;
        if (s->n == 64) { sha256_block(s, s->buf); s->n = 0; }
    }
    return 0;
}

LONG BCryptFinishHash(BCRYPT_HASH_HANDLE hash, PUCHAR out, ULONG size, ULONG flags)
{
    Sha256 *s = (Sha256 *)hash;
    uint64_t bits;
    int i;
    (void)flags;
    if (!s || !out || size != 32) return (LONG)0xC000000DL;
    bits = s->bytes * 8;
    s->buf[s->n++] = 0x80;
    if (s->n > 56) { memset(s->buf + s->n, 0, 64 - s->n); sha256_block(s, s->buf); s->n = 0; }
    memset(s->buf + s->n, 0, 56 - s->n);
    for (i = 0; i < 8; i++) s->buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_block(s, s->buf);
    for (i = 0; i < 8; i++) {
        out[i * 4] = (uint8_t)(s->h[i] >> 24); out[i * 4 + 1] = (uint8_t)(s->h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(s->h[i] >> 8); out[i * 4 + 3] = (uint8_t)s->h[i];
    }
    return 0;
}

LONG BCryptDestroyHash(BCRYPT_HASH_HANDLE hash) { free(hash); return 0; }

/* ---- Versions ---------------------------------------------------------------------------------------------- */
ULONGLONG VerSetConditionMask(ULONGLONG mask, DWORD type, BYTE condition)
{
    int i;
    for (i = 0; i < 8; i++) if (type & (1u << i)) mask |= (ULONGLONG)(condition & 7) << (i * 3);
    return mask;
}

/* ---- Process memory -------------------------------------------------------------------------------------------- */
static SIZE_T status_kb(const char *text, const char *key)
{
    const char *p = strstr(text, key);
    return p ? (SIZE_T)strtoull(p + strlen(key), NULL, 10) * 1024 : 0;
}

BOOL K32GetProcessMemoryInfo(HANDLE process, PPROCESS_MEMORY_COUNTERS c, DWORD size)
{
    char buf[4096];
    ssize_t n;
    int fd;
    (void)process;
    if (!c || size < sizeof(PROCESS_MEMORY_COUNTERS)) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    fd = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return FALSE;
    n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return FALSE;
    buf[n] = 0;
    memset(c, 0, size);
    c->cb = size;
    c->WorkingSetSize = status_kb(buf, "VmRSS:");
    c->PeakWorkingSetSize = status_kb(buf, "VmHWM:");
    c->PagefileUsage = status_kb(buf, "RssAnon:") + status_kb(buf, "VmSwap:");
    c->PeakPagefileUsage = c->PagefileUsage;
    if (size >= sizeof(PROCESS_MEMORY_COUNTERS_EX)) ((PROCESS_MEMORY_COUNTERS_EX *)c)->PrivateUsage = c->PagefileUsage;
    return TRUE;
}

/* ---- Synchronization ------------------------------------------------------------------------------------------- */
/* INIT_ONCE.Ptr: NULL not started, (void *)1 done (as InitOnceExecuteOnce leaves it), (void *)2 being initialized. */
static pthread_mutex_t s_once_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_once_cv = PTHREAD_COND_INITIALIZER;

BOOL InitOnceBeginInitialize(LPINIT_ONCE once, DWORD flags, PBOOL pending, LPVOID *context)
{
    if (!once || !pending) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (context) *context = NULL;
    if (__atomic_load_n(&once->Ptr, __ATOMIC_ACQUIRE) == (PVOID)1) { *pending = FALSE; return TRUE; }
    if (flags & INIT_ONCE_CHECK_ONLY) { SetLastError(ERROR_GEN_FAILURE); return FALSE; }
    pthread_mutex_lock(&s_once_mx);
    while (once->Ptr == (PVOID)2) pthread_cond_wait(&s_once_cv, &s_once_mx);
    if (once->Ptr == (PVOID)1) *pending = FALSE;
    else { once->Ptr = (PVOID)2; *pending = TRUE; }
    pthread_mutex_unlock(&s_once_mx);
    return TRUE;
}

BOOL InitOnceComplete(LPINIT_ONCE once, DWORD flags, LPVOID context)
{
    (void)context;
    if (!once) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    pthread_mutex_lock(&s_once_mx);
    __atomic_store_n(&once->Ptr, (flags & INIT_ONCE_INIT_FAILED) ? NULL : (PVOID)1, __ATOMIC_RELEASE);
    pthread_cond_broadcast(&s_once_cv);
    pthread_mutex_unlock(&s_once_mx);
    return TRUE;
}

BOOL InitializeCriticalSectionEx(LPCRITICAL_SECTION cs, DWORD spin, DWORD flags)
{
    (void)flags;
    InitializeCriticalSectionAndSpinCount(cs, spin);
    return TRUE;
}

/* A waitable timer's resolution is the host's (nanosleep) whatever is asked. */
HANDLE CreateWaitableTimerExW(LPSECURITY_ATTRIBUTES sa, LPCWSTR name, DWORD flags, DWORD access)
{
    (void)access;
    return CreateWaitableTimerW(sa, (flags & CREATE_WAITABLE_TIMER_MANUAL_RESET) != 0, name);
}

/* ---- The shell: a folder and its parents ------------------------------------------------------------------------ */
int SHCreateDirectoryExA(HWND w, LPCSTR path, const SECURITY_ATTRIBUTES *sa)
{
    char p[PATH_MAX];
    struct stat st;
    (void)w; (void)sa;
    if (!path || !w32_path_resolve(path, p, sizeof p)) return ERROR_BAD_PATHNAME;
    if (stat(p, &st) == 0) return S_ISDIR(st.st_mode) ? ERROR_ALREADY_EXISTS : ERROR_FILE_EXISTS;
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    if (mkdir(p, 0755) != 0 && errno != EEXIST) return (int)w32_error_from_errno(errno);
    return ERROR_SUCCESS;
}

int SHCreateDirectoryExW(HWND w, LPCWSTR path, const SECURITY_ATTRIBUTES *sa)
{
    char p[PATH_MAX];
    if (!path || WideCharToMultiByte(CP_UTF8, 0, path, -1, p, sizeof p, NULL, NULL) <= 0) return ERROR_BAD_PATHNAME;
    return SHCreateDirectoryExA(w, p, sa);
}

/* ---- The rest of what the Scenario Editor uses -------------------------------------------------------------- */
UINT SetErrorMode(UINT mode) { static UINT s_mode; UINT old = s_mode; s_mode = mode; return old; }

/* ~/.cache/MechAssault2/windows/Fonts: Windows' font file names linked to the faces fontconfig picks for them. */
static void windows_fonts(const char *dir)
{
    static const struct { const char *file, *pattern; } faces[] = {
        { "segoeui.ttf", "Segoe UI,Noto Sans,Cantarell,Ubuntu,DejaVu Sans:style=Regular" },
        { "segoeuib.ttf", "Segoe UI,Noto Sans,Cantarell,Ubuntu,DejaVu Sans:style=Bold" },
        { "impact.ttf", "Impact,Oswald,Anton,Noto Sans Display,DejaVu Sans:style=Bold:width=75" },
        { "consola.ttf", "Consolas,DejaVu Sans Mono,Noto Sans Mono:style=Regular" },
        { "arial.ttf", "Arial,Liberation Sans,DejaVu Sans:style=Regular" },
    };
    char fonts[PATH_MAX], link_path[PATH_MAX], cmd[PATH_MAX], target[PATH_MAX];
    size_t i;
    snprintf(fonts, sizeof fonts, "%s/Fonts", dir);
    make_dirs(fonts);
    for (i = 0; i < sizeof faces / sizeof faces[0]; i++) {
        FILE *p;
        size_t n;
        snprintf(link_path, sizeof link_path, "%s/%s", fonts, faces[i].file);
        if (access(link_path, R_OK) == 0) continue;
        unlink(link_path);                                     /* (a link left by a font since removed) */
        snprintf(cmd, sizeof cmd, "fc-match -f '%%{file}' '%s' 2>/dev/null", faces[i].pattern);
        if (!(p = popen(cmd, "r"))) continue;
        n = fread(target, 1, sizeof target - 1, p);
        pclose(p);
        target[n] = 0;
        /* TrueType or OpenType only (ImGui's loader); fontconfig may answer with a .pcf.gz or a .pfb */
        if (n > 4 && (strstr(target, ".ttf") || strstr(target, ".otf") || strstr(target, ".TTF")) && access(target, R_OK) == 0)
            if (symlink(target, link_path) != 0) { /* (another process made it) */ }
    }
}

UINT GetWindowsDirectoryW(LPWSTR out, UINT size)
{
    static char dir[PATH_MAX];
    wchar_t w[PATH_MAX];
    size_t n;
    if (!dir[0]) {
        xdg_base("XDG_CACHE_HOME", ".cache", dir, sizeof dir);
        strncat(dir, "/MechAssault2/windows", sizeof dir - strlen(dir) - 1);
    }
    windows_fonts(dir);
    n = w32_path_to_wide(dir, w, PATH_MAX);
    if (!out || size <= n) return (UINT)(n + 1);
    wmemcpy(out, w, n + 1);
    return (UINT)n;
}

/* The C library's environment, as wide text (a copy per name, kept: _wgetenv's pointers stay valid). */
wchar_t *_wgetenv(const wchar_t *name)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static struct { char name[128]; wchar_t *value; } cache[64];
    static int used;
    char n8[128];
    const char *v;
    wchar_t *r = NULL;
    int i, len;
    if (!name || WideCharToMultiByte(CP_UTF8, 0, name, -1, n8, sizeof n8, NULL, NULL) <= 0) return NULL;
    if (!(v = getenv(n8))) return NULL;
    pthread_mutex_lock(&lock);
    for (i = 0; i < used; i++) if (!strcmp(cache[i].name, n8)) break;
    len = MultiByteToWideChar(CP_UTF8, 0, v, -1, NULL, 0);
    if (len > 0 && (r = (wchar_t *)malloc((size_t)len * sizeof(wchar_t))) != NULL) {
        MultiByteToWideChar(CP_UTF8, 0, v, -1, r, len);
        if (i < used) { free(cache[i].value); cache[i].value = r; }          /* (the old copy may still be read: kept short) */
        else if (used < 64) { snprintf(cache[used].name, sizeof cache[used].name, "%s", n8); cache[used++].value = r; }
    }
    pthread_mutex_unlock(&lock);
    return r;
}

_invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler h)
{
    static _invalid_parameter_handler s_h;
    _invalid_parameter_handler old = s_h;
    s_h = h;        /* (glibc reports no invalid parameters: kept for the caller only) */
    return old;
}
unsigned int _set_abort_behavior(unsigned int flags, unsigned int mask) { (void)flags; (void)mask; return 0; }

HANDLE OpenFileMappingW(DWORD access, BOOL inherit, LPCWSTR name)
{
    (void)access; (void)inherit; (void)name;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return NULL;
}

BOOL Process32FirstW(HANDLE snap, LPPROCESSENTRY32W e) { (void)snap; (void)e; SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
BOOL Process32NextW(HANDLE snap, LPPROCESSENTRY32W e) { (void)snap; (void)e; SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
BOOL OpenProcessToken(HANDLE p, DWORD access, PHANDLE token) { (void)p; (void)access; if (token) *token = NULL; SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
BOOL GetTokenInformation(HANDLE t, TOKEN_INFORMATION_CLASS c, LPVOID info, DWORD size, PDWORD needed)
{ (void)t; (void)c; (void)info; (void)size; if (needed) *needed = 0; SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
BOOL ConvertSidToStringSidW(PSID sid, LPWSTR *out) { (void)sid; if (out) *out = NULL; SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
BOOL CancelSynchronousIo(HANDLE thread) { (void)thread; SetLastError(ERROR_NOT_FOUND); return FALSE; }

HANDLE OpenMutexW(DWORD access, BOOL inherit, LPCWSTR name)
{
    (void)access; (void)inherit; (void)name;    /* (named objects are not shared between processes here) */
    SetLastError(ERROR_FILE_NOT_FOUND);
    return NULL;
}

/* ---- Resources ------------------------------------------------------------------------------------------------- */
static HRSRC find_resource(uintptr_t name, uintptr_t type)
{
    const W32Resource *r;
    if (!w32_resources || name > 0xFFFF || type > 0xFFFF) { SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND); return NULL; }
    for (r = w32_resources; r->data; r++)
        if (r->id == name && r->type == type) return (HRSRC)r;
    SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND);
    return NULL;
}
HRSRC FindResourceW(HMODULE m, LPCWSTR name, LPCWSTR type) { (void)m; return find_resource((uintptr_t)name, (uintptr_t)type); }
HRSRC FindResourceA(HMODULE m, LPCSTR name, LPCSTR type) { (void)m; return find_resource((uintptr_t)name, (uintptr_t)type); }
HGLOBAL LoadResource(HMODULE m, HRSRC r) { (void)m; return (HGLOBAL)r; }
LPVOID LockResource(HGLOBAL g) { return g ? (LPVOID)((const W32Resource *)g)->data : NULL; }
DWORD SizeofResource(HMODULE m, HRSRC r) { (void)m; return r ? (DWORD)(((const W32Resource *)r)->end - ((const W32Resource *)r)->data) : 0; }
