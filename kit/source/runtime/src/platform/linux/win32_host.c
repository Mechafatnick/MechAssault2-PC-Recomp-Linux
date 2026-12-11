/* win32_host.c -- files and paths for the PC layer on Linux (win32_host.h).
 *
 * The kernel's file code is the Windows code (kernel_file.c): it opens host files with CreateFileW, reads them with
 * OVERLAPPED offsets, asks for their information by class and renames them by handle. Everything it needs is here,
 * on POSIX, with the Win32 error codes it tests for. Handles are the platform layer's file objects
 * (w32_open_handle), so CloseHandle and the wait functions treat them as they treat everything else. */
#define _GNU_SOURCE 1
#include <windows.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ---- Errors -------------------------------------------------------------------------------------------------- */
DWORD w32_error_from_errno(int e)
{
    switch (e) {
    case 0:            return ERROR_SUCCESS;
    case ENOENT:       return ERROR_FILE_NOT_FOUND;
    case ENOTDIR:      return ERROR_PATH_NOT_FOUND;
    case EEXIST:       return ERROR_ALREADY_EXISTS;
    case EACCES:
    case EPERM:
    case EROFS:
    case EISDIR:       return ERROR_ACCESS_DENIED;
    case ENOTEMPTY:    return ERROR_DIR_NOT_EMPTY;
    case ENOSPC:
    case EDQUOT:       return ERROR_DISK_FULL;
    case EMFILE:
    case ENFILE:       return ERROR_TOO_MANY_OPEN_FILES;
    case ENAMETOOLONG: return ERROR_FILENAME_EXCED_RANGE;
    case EBADF:        return ERROR_INVALID_HANDLE;
    case EINVAL:       return ERROR_INVALID_PARAMETER;
    case ENOMEM:       return ERROR_NOT_ENOUGH_MEMORY;
    case EBUSY:
    case ETXTBSY:      return ERROR_SHARING_VIOLATION;
    case EXDEV:        return ERROR_NOT_SAME_DEVICE;
    case EPIPE:        return ERROR_BROKEN_PIPE;
    case EAGAIN:       return ERROR_IO_PENDING;
    default:           return ERROR_GEN_FAILURE;
    }
}

static BOOL fail_errno(void)
{
    SetLastError(w32_error_from_errno(errno));
    return FALSE;
}

/* ---- Paths --------------------------------------------------------------------------------------------------- */
/* One component of dir that matches name without regard to case; 1 when found (copied into out). */
static int match_component(const char *dir, const char *name, char *out, size_t size)
{
    DIR *d = opendir(*dir ? dir : "/");
    struct dirent *e;
    int found = 0;

    if (!d) return 0;
    while ((e = readdir(d)) != NULL) {
        if (strcasecmp(e->d_name, name) == 0 && strlen(e->d_name) < size) {
            strcpy(out, e->d_name);
            found = 1;
            if (strcmp(e->d_name, name) == 0) break;    /* an exact match wins */
        }
    }
    closedir(d);
    return found;
}

char *w32_path_resolve(const char *in, char *out, size_t size)
{
    char src[PATH_MAX], comp[NAME_MAX + 1];
    const char *p;
    size_t n = 0, i;
    int missing = 0;

    if (!in || !out || !size) return NULL;
    snprintf(src, sizeof src, "%s", in);
    for (i = 0; src[i]; i++) if (src[i] == '\\') src[i] = '/';
    p = src;
    /* \\?\ long-path prefix. */
    if (!strncmp(p, "//?/", 4)) p += 4;
    /* "Z:/home/..." is Wine's name for "/home/..." and the form this layer hands paths back in
     * (w32_path_to_windows); any drive letter is taken as the root. */
    if (((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z') && p[1] == ':') p += 2;

    /* Fast path: the path exists as written. */
    if (access(p, F_OK) == 0) {
        if (strlen(p) >= size) return NULL;
        strcpy(out, p);
        return out;
    }

    if (*p == '/') { out[n++] = '/'; while (*p == '/') p++; }
    else out[0] = 0;
    out[n] = 0;
    while (*p) {
        const char *end = strchr(p, '/');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > NAME_MAX) return NULL;
        memcpy(comp, p, len);
        comp[len] = 0;
        p += len;
        while (*p == '/') p++;
        if (!len || !strcmp(comp, ".")) continue;
        if (!missing && strcmp(comp, "..")) {
            char found[NAME_MAX + 1], test[PATH_MAX];
            snprintf(test, sizeof test, "%s%s", n ? out : ".", n && out[n - 1] != '/' ? "/" : "");
            if (n == 0) test[0] = 0;
            snprintf(test + strlen(test), sizeof test - strlen(test), "%s", comp);
            if (access(test, F_OK) != 0) {
                if (match_component(n ? out : ".", comp, found, sizeof found)) strcpy(comp, found);
                else missing = 1;
            }
        }
        len = strlen(comp);
        if (n + len + 2 > size) return NULL;
        if (n && out[n - 1] != '/') out[n++] = '/';
        memcpy(out + n, comp, len);
        n += len;
        out[n] = 0;
    }
    if (!n) { if (size < 2) return NULL; strcpy(out, "."); }
    return out;
}

char *w32_path_resolve_w(const wchar_t *in, char *out, size_t size)
{
    char utf8[PATH_MAX];
    if (!in) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, in, -1, utf8, sizeof utf8, NULL, NULL) <= 0) return NULL;
    return w32_path_resolve(utf8, out, size);
}

/* A program written with std::filesystem (the Scenario Editor) defines w32_posix_paths = 1: the paths this layer hands
 * back stay in Linux's form, which std::filesystem takes; the game's C code gets Windows' ("Z:\\home\\..."), whose
 * backslashes it cuts at. Both forms are taken everywhere a path comes in (w32_path_resolve). */
extern const int w32_posix_paths __attribute__((weak));

char *w32_path_to_windows(const char *in, char *out, size_t size)
{
    size_t n = 0, i;
    if (!in || !out || size < 3) return NULL;
    if (&w32_posix_paths && w32_posix_paths) {
        if (strlen(in) >= size) return NULL;
        return strcpy(out, in);
    }
    if (in[0] == '/') { out[0] = 'Z'; out[1] = ':'; n = 2; }
    for (i = 0; in[i]; i++) {
        if (n + 1 >= size) { out[n] = 0; return NULL; }
        out[n++] = in[i] == '/' ? '\\' : in[i];
    }
    out[n] = 0;
    return out;
}

size_t w32_path_to_wide(const char *in, wchar_t *out, size_t count)
{
    char win[PATH_MAX + 8];
    int n;
    if (!w32_path_to_windows(in, win, sizeof win)) return 0;
    n = MultiByteToWideChar(CP_UTF8, 0, win, -1, out, (int)count);
    return n > 0 ? (size_t)(n - 1) : 0;
}

/* ---- The C library's path functions, for paths in Windows form (msvc_compat.h routes them here) ---------------- */
#undef fopen
#undef remove
#undef rename
#undef freopen
/* MSVC's mode letters: t (text), N, D, T, S, R and the ccs= suffix mean nothing here. */
static void c_mode(const char *mode, char *m, size_t size)
{
    size_t i, n = 0;
    for (i = 0; mode[i] && mode[i] != ',' && n + 1 < size; i++)
        if (strchr("rwa+bxe", mode[i])) m[n++] = mode[i];
    m[n] = 0;
}

/* Windows' device names: NUL is /dev/null; CONOUT$ and CONIN$ are the console, which a Linux program already has on
 * its standard streams (""). NULL for an ordinary path. */
static const char *dos_device(const char *path)
{
    if (!strcasecmp(path, "NUL") || !strcasecmp(path, "\\\\.\\NUL")) return "/dev/null";
    if (!strcasecmp(path, "CONOUT$") || !strcasecmp(path, "CONIN$") || !strcasecmp(path, "CON")) return "";
    return NULL;
}

FILE *ma2_fopen(const char *path, const char *mode)
{
    char p[PATH_MAX], m[16];
    const char *dev;
    if (!path || !mode) { errno = EINVAL; return NULL; }
    c_mode(mode, m, sizeof m);
    if ((dev = dos_device(path)) != NULL) return fopen(*dev ? dev : (strchr(m, 'r') ? "/dev/stdin" : "/dev/stdout"), m);
    if (!w32_path_resolve(path, p, sizeof p)) { errno = ENAMETOOLONG; return NULL; }
    return fopen(p, m);
}

/* freopen: the same paths as fopen (the game sends stderr to its log, Z:\\...\\Logs\\<time>.log, and stdout to NUL).
 * The console's names leave the stream as it is. */
FILE *ma2_freopen(const char *path, const char *mode, FILE *stream)
{
    char p[PATH_MAX], m[16];
    const char *dev;
    if (!mode || !stream) { errno = EINVAL; return NULL; }
    c_mode(mode, m, sizeof m);
    if (!path) return freopen(NULL, m, stream);
    if ((dev = dos_device(path)) != NULL) return *dev ? freopen(dev, m, stream) : stream;
    if (!w32_path_resolve(path, p, sizeof p)) { errno = ENAMETOOLONG; return NULL; }
    return freopen(p, m, stream);
}

FILE *ma2_wfreopen(const wchar_t *path, const wchar_t *mode, FILE *stream)
{
    char p[PATH_MAX], m[16];
    if (!mode || (path && WideCharToMultiByte(CP_UTF8, 0, path, -1, p, sizeof p, NULL, NULL) <= 0) ||
        WideCharToMultiByte(CP_UTF8, 0, mode, -1, m, sizeof m, NULL, NULL) <= 0) { errno = EINVAL; return NULL; }
    return ma2_freopen(path ? p : NULL, m, stream);
}

FILE *ma2_wfopen(const wchar_t *path, const wchar_t *mode)
{
    char p[PATH_MAX], m[16];
    if (!path || !mode) { errno = EINVAL; return NULL; }
    if (WideCharToMultiByte(CP_UTF8, 0, path, -1, p, sizeof p, NULL, NULL) <= 0 ||
        WideCharToMultiByte(CP_UTF8, 0, mode, -1, m, sizeof m, NULL, NULL) <= 0) { errno = EINVAL; return NULL; }
    return ma2_fopen(p, m);
}

int ma2_remove(const char *path)
{
    char p[PATH_MAX];
    if (!w32_path_resolve(path, p, sizeof p)) { errno = ENAMETOOLONG; return -1; }
    return remove(p);
}

int ma2_rename(const char *from, const char *to)
{
    char a[PATH_MAX], b[PATH_MAX];
    if (!w32_path_resolve(from, a, sizeof a) || !w32_path_resolve(to, b, sizeof b)) { errno = ENAMETOOLONG; return -1; }
    return rename(a, b);
}

int ma2_wremove(const wchar_t *path)
{
    char p[PATH_MAX];
    if (!w32_path_resolve_w(path, p, sizeof p)) { errno = EINVAL; return -1; }
    return remove(p);
}

static int utf8_from_wide(const wchar_t *w, char *out, size_t size)
{
    return w && WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL) > 0;
}

/* ---- Time ---------------------------------------------------------------------------------------------------- */
#define EPOCH_DIFF_100NS 116444736000000000ULL

static FILETIME ft_from_timespec(struct timespec t)
{
    uint64_t v = (uint64_t)t.tv_sec * 10000000ULL + (uint64_t)t.tv_nsec / 100ULL + EPOCH_DIFF_100NS;
    FILETIME ft = { (DWORD)v, (DWORD)(v >> 32) };
    return ft;
}

static struct timespec timespec_from_ft(const FILETIME *ft)
{
    uint64_t v = ((uint64_t)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    struct timespec t;
    v = v > EPOCH_DIFF_100NS ? v - EPOCH_DIFF_100NS : 0;
    t.tv_sec = (time_t)(v / 10000000ULL);
    t.tv_nsec = (long)(v % 10000000ULL) * 100;
    return t;
}

LONG CompareFileTime(const FILETIME *a, const FILETIME *b)
{
    uint64_t x = ((uint64_t)a->dwHighDateTime << 32) | a->dwLowDateTime;
    uint64_t y = ((uint64_t)b->dwHighDateTime << 32) | b->dwLowDateTime;
    return x < y ? -1 : x > y ? 1 : 0;
}



BOOL FileTimeToLocalFileTime(const FILETIME *ft, LPFILETIME local)
{
    struct timespec t = timespec_from_ft(ft);
    struct tm tm;
    localtime_r(&t.tv_sec, &tm);
    t.tv_sec += tm.tm_gmtoff;
    *local = ft_from_timespec(t);
    return TRUE;
}

static DWORD attributes_of(const struct stat *st, const char *name)
{
    DWORD a = 0;
    if (S_ISDIR(st->st_mode)) a |= FILE_ATTRIBUTE_DIRECTORY;
    if (!(st->st_mode & S_IWUSR)) a |= FILE_ATTRIBUTE_READONLY;
    if (name && name[0] == '.' && strcmp(name, ".") && strcmp(name, "..")) a |= FILE_ATTRIBUTE_HIDDEN;
    return a ? a : FILE_ATTRIBUTE_NORMAL;
}

/* ---- Opening ------------------------------------------------------------------------------------------------- */
HANDLE CreateFileA(LPCSTR name, DWORD desired, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags,
                   HANDLE templ)
{
    char path[PATH_MAX];
    struct stat st;
    int rw = O_RDONLY, extra = 0, fd, existed;
    /* The specific rights count as much as the generic ones: the game's kernel opens with FILE_WRITE_DATA (NT's
     * NtCreateFile rights), and a descriptor opened read-only then fails every write with EBADF (error 6). */
    int want_w = (desired & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
    int want_r = (desired & (GENERIC_READ | GENERIC_ALL | GENERIC_EXECUTE | FILE_READ_DATA | FILE_EXECUTE)) != 0;
    /* Rights that change the file's attributes or name but not its bytes, and MAXIMUM_ALLOWED: writable if this user
     * may write the file, else read-only (Windows grants what it can for these; a read-only file still opens). */
    int maybe_w = !want_w && (desired & (FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | DELETE | WRITE_DAC | WRITE_OWNER |
                                         MAXIMUM_ALLOWED)) != 0;

    (void)share; (void)sa; (void)templ;
    if (!name || !w32_path_resolve(name, path, sizeof path)) {
        SetLastError(name ? ERROR_FILENAME_EXCED_RANGE : ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    existed = stat(path, &st) == 0;
    if (existed && S_ISDIR(st.st_mode)) {
        /* A directory opens only with backup semantics, as on Windows. */
        if (!(flags & FILE_FLAG_BACKUP_SEMANTICS)) { SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE; }
        fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) { fail_errno(); return INVALID_HANDLE_VALUE; }
        return w32_open_handle(fd, path);
    }
    if (want_w && want_r) rw = O_RDWR;
    else if (want_w) rw = O_WRONLY;
    else if (maybe_w) rw = O_RDWR;
    switch (disp) {
    case CREATE_NEW:        extra = O_CREAT | O_EXCL; break;
    case CREATE_ALWAYS:     extra = O_CREAT | O_TRUNC; break;
    case OPEN_ALWAYS:       extra = O_CREAT; break;
    case TRUNCATE_EXISTING: extra = O_TRUNC; break;
    case OPEN_EXISTING:
    default:                extra = 0; break;
    }
    if ((extra & (O_CREAT | O_TRUNC)) && rw == O_RDONLY) rw = O_RDWR;
    fd = open(path, rw | extra | O_CLOEXEC, 0644);
    if (fd < 0 && maybe_w && (errno == EACCES || errno == EROFS || errno == EPERM)) fd = open(path, O_RDONLY | extra | O_CLOEXEC, 0644);
    if (fd < 0) {
        DWORD e = w32_error_from_errno(errno);
        if (errno == EEXIST) e = ERROR_FILE_EXISTS;
        else if (errno == ENOENT) {
            /* The file, or the folder it would be in? */
            char parent[PATH_MAX], *slash;
            snprintf(parent, sizeof parent, "%s", path);
            slash = strrchr(parent, '/');
            if (slash && slash != parent) { *slash = 0; if (access(parent, F_OK) != 0) e = ERROR_PATH_NOT_FOUND; }
        }
        SetLastError(e);
        return INVALID_HANDLE_VALUE;
    }
    if (flags & FILE_FLAG_DELETE_ON_CLOSE) unlink(path);   /* gone when the last descriptor closes */
    /* Win32: OPEN_ALWAYS and CREATE_ALWAYS succeed on an existing file and say so. */
    SetLastError((existed && (disp == OPEN_ALWAYS || disp == CREATE_ALWAYS)) ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS);
    return w32_open_handle(fd, path);
}

HANDLE CreateFileW(LPCWSTR name, DWORD desired, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags,
                   HANDLE templ)
{
    char utf8[PATH_MAX];
    if (!utf8_from_wide(name, utf8, sizeof utf8)) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    return CreateFileA(utf8, desired, share, sa, disp, flags, templ);
}

HANDLE CreateFile2(LPCWSTR path, DWORD access, DWORD share, DWORD disposition, LPCREATEFILE2_EXTENDED_PARAMETERS ext)
{
    DWORD flags = ext ? (ext->dwFileAttributes | ext->dwFileFlags) : FILE_ATTRIBUTE_NORMAL;
    return CreateFileW(path, access, share, ext ? ext->lpSecurityAttributes : NULL, disposition, flags,
                       ext ? ext->hTemplateFile : NULL);
}

HANDLE ReOpenFile(HANDLE h, DWORD desired, DWORD share, DWORD flags)
{
    const char *path = w32_handle_path(h);
    if (!path) { SetLastError(ERROR_INVALID_HANDLE); return INVALID_HANDLE_VALUE; }
    return CreateFileA(path, desired, share, NULL, OPEN_EXISTING, flags, NULL);
}

/* ---- Reading and writing ------------------------------------------------------------------------------------- */
/* An OVERLAPPED request is done at once, at its offset: the file position is not used or moved, as on Windows.
 * Internal is the status (0, or STATUS_PENDING while it would be in flight) and InternalHigh the byte count, and the
 * event is signalled, so GetOverlappedResult and a wait on the event see a completed request. */
static void overlapped_done(LPOVERLAPPED o, ssize_t n, int error)
{
    o->Internal = error ? 0xC0000001u : 0;
    o->InternalHigh = n > 0 ? (ULONG_PTR)n : 0;
    if (o->hEvent) SetEvent(o->hEvent);
}

BOOL ReadFile(HANDLE h, LPVOID buf, DWORD len, LPDWORD nread, void *overlapped)
{
    LPOVERLAPPED o = (LPOVERLAPPED)overlapped;
    int fd = w32_handle_fd(h);
    ssize_t n;

    if (nread) *nread = 0;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (o) {
        off_t at = (off_t)(((uint64_t)o->OffsetHigh << 32) | o->Offset);
        do n = pread(fd, buf, len, at); while (n < 0 && errno == EINTR);
        overlapped_done(o, n, n < 0);
    } else {
        do n = read(fd, buf, len); while (n < 0 && errno == EINTR);
    }
    if (n < 0 && errno == EBADF) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }   /* (opened without read access) */
    if (n < 0) return fail_errno();
    if (nread) *nread = (DWORD)n;
    /* Win32: an overlapped read at or past the end fails with ERROR_HANDLE_EOF; a plain one returns 0 bytes. */
    if (o && n == 0 && len) { SetLastError(ERROR_HANDLE_EOF); return FALSE; }
    return TRUE;
}

BOOL ReadFileEx(HANDLE h, LPVOID buf, DWORD len, LPOVERLAPPED o, LPOVERLAPPED_COMPLETION_ROUTINE done)
{
    DWORD n = 0;
    BOOL ok = ReadFile(h, buf, len, &n, o);
    if (done) done(ok ? 0 : GetLastError(), n, o);
    return ok || GetLastError() == ERROR_HANDLE_EOF;
}

BOOL WriteFile(HANDLE h, LPCVOID buf, DWORD len, LPDWORD nwritten, void *overlapped)
{
    LPOVERLAPPED o = (LPOVERLAPPED)overlapped;
    int fd = w32_handle_fd(h);
    ssize_t n;

    if (nwritten) *nwritten = 0;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (o) {
        off_t at = (off_t)(((uint64_t)o->OffsetHigh << 32) | o->Offset);
        if (o->Offset == 0xFFFFFFFFu && o->OffsetHigh == 0xFFFFFFFFu) at = lseek(fd, 0, SEEK_END);   /* append */
        do n = pwrite(fd, buf, len, at); while (n < 0 && errno == EINTR);
        overlapped_done(o, n, n < 0);
    } else {
        do n = write(fd, buf, len); while (n < 0 && errno == EINTR);
    }
    /* A handle opened without write access: Windows says ERROR_ACCESS_DENIED, not an invalid handle. */
    if (n < 0 && errno == EBADF) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (n < 0) return fail_errno();
    if (nwritten) *nwritten = (DWORD)n;
    return TRUE;
}

BOOL GetOverlappedResult(HANDLE h, LPOVERLAPPED o, LPDWORD bytes, BOOL wait)
{
    (void)h; (void)wait;
    if (!o) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (bytes) *bytes = (DWORD)o->InternalHigh;
    if (o->Internal) { SetLastError(ERROR_GEN_FAILURE); return FALSE; }
    return TRUE;
}

BOOL CancelIoEx(HANDLE h, LPOVERLAPPED o)
{
    (void)h; (void)o;
    SetLastError(ERROR_NOT_FOUND);    /* nothing is ever in flight */
    return FALSE;
}

BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, PLARGE_INTEGER newpos, DWORD method)
{
    int fd = w32_handle_fd(h);
    int whence = method == FILE_CURRENT ? SEEK_CUR : method == FILE_END ? SEEK_END : SEEK_SET;
    off_t r;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    r = lseek(fd, (off_t)distance.QuadPart, whence);
    if (r < 0) { SetLastError(ERROR_NEGATIVE_SEEK); return FALSE; }
    if (newpos) newpos->QuadPart = (LONGLONG)r;
    return TRUE;
}

DWORD SetFilePointer(HANDLE h, LONG distance, PLONG high, DWORD method)
{
    LARGE_INTEGER d, r;
    d.QuadPart = high ? (((LONGLONG)*high) << 32) | (DWORD)distance : (LONGLONG)distance;
    if (!SetFilePointerEx(h, d, &r, method)) return INVALID_SET_FILE_POINTER;
    if (high) *high = (LONG)(r.QuadPart >> 32);
    return (DWORD)r.QuadPart;
}

BOOL SetEndOfFile(HANDLE h)
{
    int fd = w32_handle_fd(h);
    off_t at;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    at = lseek(fd, 0, SEEK_CUR);
    if (at < 0 || ftruncate(fd, at) != 0) return fail_errno();
    return TRUE;
}

DWORD GetFileType(HANDLE h)
{
    struct stat st;
    int fd = w32_handle_fd(h);
    if (h == GetStdHandle(STD_OUTPUT_HANDLE) || h == GetStdHandle(STD_ERROR_HANDLE) || h == GetStdHandle(STD_INPUT_HANDLE))
        fd = h == GetStdHandle(STD_INPUT_HANDLE) ? 0 : h == GetStdHandle(STD_OUTPUT_HANDLE) ? 1 : 2;
    if (fd < 0 || fstat(fd, &st) != 0) { SetLastError(ERROR_INVALID_HANDLE); return FILE_TYPE_UNKNOWN; }
    if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) return FILE_TYPE_PIPE;
    if (S_ISCHR(st.st_mode)) return FILE_TYPE_CHAR;
    return FILE_TYPE_DISK;
}

/* ---- Information by handle ----------------------------------------------------------------------------------- */
BOOL GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION info)
{
    struct stat st;
    int fd = w32_handle_fd(h);
    const char *path = w32_handle_path(h);
    if (fd < 0 || fstat(fd, &st) != 0 || !info) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    memset(info, 0, sizeof *info);
    info->dwFileAttributes = attributes_of(&st, path ? (strrchr(path, '/') ? strrchr(path, '/') + 1 : path) : NULL);
    info->ftCreationTime = ft_from_timespec(st.st_ctim);
    info->ftLastAccessTime = ft_from_timespec(st.st_atim);
    info->ftLastWriteTime = ft_from_timespec(st.st_mtim);
    info->dwVolumeSerialNumber = (DWORD)st.st_dev;
    info->nFileSizeHigh = (DWORD)((uint64_t)st.st_size >> 32);
    info->nFileSizeLow = (DWORD)st.st_size;
    info->nNumberOfLinks = (DWORD)st.st_nlink;
    info->nFileIndexHigh = (DWORD)((uint64_t)st.st_ino >> 32);
    info->nFileIndexLow = (DWORD)st.st_ino;
    return TRUE;
}

BOOL GetFileTime(HANDLE h, LPFILETIME created, LPFILETIME accessed, LPFILETIME written)
{
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(h, &i)) return FALSE;
    if (created) *created = i.ftCreationTime;
    if (accessed) *accessed = i.ftLastAccessTime;
    if (written) *written = i.ftLastWriteTime;
    return TRUE;
}

BOOL GetFileInformationByHandleEx(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID info, DWORD size)
{
    struct stat st;
    int fd = w32_handle_fd(h);
    if (fd < 0 || fstat(fd, &st) != 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    switch (cls) {
    case FileBasicInfo: {
        FILE_BASIC_INFO *b = (FILE_BASIC_INFO *)info;
        FILETIME c = ft_from_timespec(st.st_ctim), a = ft_from_timespec(st.st_atim), w = ft_from_timespec(st.st_mtim);
        if (size < sizeof *b) break;
        b->CreationTime.QuadPart = ((LONGLONG)c.dwHighDateTime << 32) | c.dwLowDateTime;
        b->LastAccessTime.QuadPart = ((LONGLONG)a.dwHighDateTime << 32) | a.dwLowDateTime;
        b->LastWriteTime.QuadPart = ((LONGLONG)w.dwHighDateTime << 32) | w.dwLowDateTime;
        b->ChangeTime = b->LastWriteTime;
        b->FileAttributes = attributes_of(&st, NULL);
        return TRUE;
    }
    case FileStandardInfo: {
        FILE_STANDARD_INFO *s = (FILE_STANDARD_INFO *)info;
        if (size < sizeof *s) break;
        s->AllocationSize.QuadPart = (LONGLONG)st.st_blocks * 512;
        s->EndOfFile.QuadPart = (LONGLONG)st.st_size;
        s->NumberOfLinks = (DWORD)st.st_nlink;
        s->DeletePending = 0;
        s->Directory = S_ISDIR(st.st_mode);
        return TRUE;
    }
    case FileStorageInfo: {
        FILE_STORAGE_INFO *s = (FILE_STORAGE_INFO *)info;
        struct statvfs v;
        ULONG sector = (fstatvfs(fd, &v) == 0 && v.f_bsize) ? (ULONG)(v.f_bsize < 4096 ? v.f_bsize : 4096) : 512;
        if (size < sizeof *s) break;
        memset(s, 0, sizeof *s);
        s->LogicalBytesPerSector = 512;
        s->PhysicalBytesPerSectorForAtomicity = s->PhysicalBytesPerSectorForPerformance =
            s->FileSystemEffectivePhysicalBytesPerSectorForAtomicity = sector;
        return TRUE;
    }
    default:
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    return FALSE;
}

BOOL SetFileInformationByHandle(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID info, DWORD size)
{
    int fd = w32_handle_fd(h);
    const char *path = w32_handle_path(h);
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    switch (cls) {
    case FileEndOfFileInfo:
        if (ftruncate(fd, (off_t)((FILE_END_OF_FILE_INFO *)info)->EndOfFile.QuadPart) != 0) return fail_errno();
        return TRUE;
    case FileAllocationInfo: {
        off_t want = (off_t)((FILE_ALLOCATION_INFO *)info)->AllocationSize.QuadPart;
        struct stat st;
        /* Windows truncates a file to a smaller allocation; a larger one only reserves space. */
        if (fstat(fd, &st) == 0 && want < st.st_size && ftruncate(fd, want) != 0) return fail_errno();
        return TRUE;
    }
    case FileBasicInfo: {
        FILE_BASIC_INFO *b = (FILE_BASIC_INFO *)info;
        struct timespec ts[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } };
        if (b->LastAccessTime.QuadPart) {
            FILETIME a = { (DWORD)b->LastAccessTime.QuadPart, (DWORD)(b->LastAccessTime.QuadPart >> 32) };
            ts[0] = timespec_from_ft(&a);
        }
        if (b->LastWriteTime.QuadPart) {
            FILETIME w = { (DWORD)b->LastWriteTime.QuadPart, (DWORD)(b->LastWriteTime.QuadPart >> 32) };
            ts[1] = timespec_from_ft(&w);
        }
        futimens(fd, ts);
        return TRUE;
    }
    case FileDispositionInfo:
        if (((FILE_DISPOSITION_INFO *)info)->DeleteFile && path && unlink(path) != 0 && errno != ENOENT)
            return fail_errno();
        return TRUE;
    case FileRenameInfo: {
        FILE_RENAME_INFO *r = (FILE_RENAME_INFO *)info;
        char to[PATH_MAX];
        wchar_t name[PATH_MAX];
        size_t chars = r->FileNameLength / sizeof(WCHAR);
        if (!path || chars >= PATH_MAX) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
        wmemcpy(name, r->FileName, chars);
        name[chars] = 0;
        if (!w32_path_resolve_w(name, to, sizeof to)) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return FALSE; }
        if (!r->ReplaceIfExists && access(to, F_OK) == 0) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
        if (rename(path, to) != 0) return fail_errno();
        w32_handle_set_path(h, to);
        return TRUE;
    }
    default:
        (void)size;
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
}

BOOL SetFileTime(HANDLE h, const FILETIME *created, const FILETIME *accessed, const FILETIME *written)
{
    struct timespec ts[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } };
    int fd = w32_handle_fd(h);
    (void)created;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (accessed) ts[0] = timespec_from_ft(accessed);
    if (written) ts[1] = timespec_from_ft(written);
    if (futimens(fd, ts) != 0) return fail_errno();
    return TRUE;
}

DWORD GetFinalPathNameByHandleA(HANDLE h, LPSTR out, DWORD count, DWORD flags)
{
    const char *path = w32_handle_path(h);
    char real[PATH_MAX];
    size_t n;
    (void)flags;
    if (!path) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    char win[PATH_MAX + 8];
    if (!realpath(path, real)) snprintf(real, sizeof real, "%s", path);
    if (!w32_path_to_windows(real, win, sizeof win)) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return 0; }
    n = strlen(win);
    if (!out || count <= n) return (DWORD)(n + 1);
    memcpy(out, win, n + 1);
    return (DWORD)n;
}

DWORD GetFinalPathNameByHandleW(HANDLE h, LPWSTR out, DWORD count, DWORD flags)
{
    char utf8[PATH_MAX];
    wchar_t wide[PATH_MAX];
    size_t n;
    if (GetFinalPathNameByHandleA(h, utf8, sizeof utf8, flags) == 0) return 0;
    n = (size_t)MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, PATH_MAX);
    n = n ? n - 1 : 0;
    if (!out || count <= n) return (DWORD)(n + 1);
    wmemcpy(out, wide, n + 1);
    return (DWORD)n;
}

/* ---- By name ------------------------------------------------------------------------------------------------- */
BOOL DeleteFileW(LPCWSTR path)
{
    char p[PATH_MAX];
    if (!w32_path_resolve_w(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (unlink(p) != 0) return fail_errno();
    return TRUE;
}

BOOL CreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sa)
{
    char p[PATH_MAX];
    if (!utf8_from_wide(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return CreateDirectoryA(p, sa);
}

BOOL RemoveDirectoryW(LPCWSTR path)
{
    char p[PATH_MAX];
    if (!utf8_from_wide(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return RemoveDirectoryA(p);
}

static BOOL attribute_data(const char *utf8, WIN32_FILE_ATTRIBUTE_DATA *d)
{
    char p[PATH_MAX];
    struct stat st;
    const char *base;
    if (!w32_path_resolve(utf8, p, sizeof p) || stat(p, &st) != 0) {
        DWORD e = w32_error_from_errno(errno);
        SetLastError(e);
        return FALSE;
    }
    base = strrchr(p, '/') ? strrchr(p, '/') + 1 : p;
    d->dwFileAttributes = attributes_of(&st, base);
    d->ftCreationTime = ft_from_timespec(st.st_ctim);
    d->ftLastAccessTime = ft_from_timespec(st.st_atim);
    d->ftLastWriteTime = ft_from_timespec(st.st_mtim);
    d->nFileSizeHigh = (DWORD)((uint64_t)st.st_size >> 32);
    d->nFileSizeLow = (DWORD)st.st_size;
    return TRUE;
}

DWORD GetFileAttributesW(LPCWSTR path)
{
    char p[PATH_MAX];
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!utf8_from_wide(path, p, sizeof p) || !attribute_data(p, &d)) return INVALID_FILE_ATTRIBUTES;
    return d.dwFileAttributes;
}

BOOL GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID info)
{
    if (level != GetFileExInfoStandard || !path || !info) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return attribute_data(path, (WIN32_FILE_ATTRIBUTE_DATA *)info);
}

BOOL GetFileAttributesExW(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID info)
{
    char p[PATH_MAX];
    if (!utf8_from_wide(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return GetFileAttributesExA(p, level, info);
}

BOOL SetFileAttributesA(LPCSTR path, DWORD attributes)
{
    char p[PATH_MAX];
    struct stat st;
    if (!w32_path_resolve(path, p, sizeof p) || stat(p, &st) != 0) return fail_errno();
    mode_t m = st.st_mode & 07777;
    m = (attributes & FILE_ATTRIBUTE_READONLY) ? (m & ~(mode_t)0222) : (m | S_IWUSR);
    if (chmod(p, m) != 0) return fail_errno();
    return TRUE;
}

BOOL SetFileAttributesW(LPCWSTR path, DWORD attributes)
{
    char p[PATH_MAX];
    if (!utf8_from_wide(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return SetFileAttributesA(p, attributes);
}

static BOOL copy_file(const char *from, const char *to, BOOL fail_if_exists)
{
    char buf[65536];
    int in, out;
    ssize_t n;
    struct stat st;
    if ((in = open(from, O_RDONLY | O_CLOEXEC)) < 0) return fail_errno();
    fstat(in, &st);
    out = open(to, O_WRONLY | O_CREAT | O_CLOEXEC | (fail_if_exists ? O_EXCL : O_TRUNC), st.st_mode & 0777);
    if (out < 0) { int e = errno; close(in); errno = e; if (e == EEXIST) { SetLastError(ERROR_FILE_EXISTS); return FALSE; } return fail_errno(); }
    while ((n = read(in, buf, sizeof buf)) > 0) {
        char *p = buf;
        while (n > 0) {
            ssize_t w = write(out, p, (size_t)n);
            if (w < 0) { int e = errno; close(in); close(out); errno = e; return fail_errno(); }
            p += w; n -= w;
        }
    }
    close(in);
    if (close(out) != 0 || n < 0) return fail_errno();
    return TRUE;
}

BOOL CopyFileA(LPCSTR from, LPCSTR to, BOOL fail_if_exists)
{
    char f[PATH_MAX], t[PATH_MAX];
    if (!w32_path_resolve(from, f, sizeof f) || !w32_path_resolve(to, t, sizeof t)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return copy_file(f, t, fail_if_exists);
}

BOOL CopyFileW(LPCWSTR from, LPCWSTR to, BOOL fail_if_exists)
{
    char f[PATH_MAX], t[PATH_MAX];
    if (!w32_path_resolve_w(from, f, sizeof f) || !w32_path_resolve_w(to, t, sizeof t)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return copy_file(f, t, fail_if_exists);
}

BOOL CopyFileExA(LPCSTR from, LPCSTR to, void *progress, void *data, BOOL *cancel, DWORD flags)
{
    (void)progress; (void)data; (void)cancel;
    return CopyFileA(from, to, (flags & COPY_FILE_FAIL_IF_EXISTS) != 0);
}

static BOOL move_file(const char *f, const char *t, DWORD flags)
{
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && access(t, F_OK) == 0) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
    if (rename(f, t) == 0) {
        if (flags & MOVEFILE_WRITE_THROUGH) { int d = open(t, O_RDONLY | O_CLOEXEC); if (d >= 0) { fsync(d); close(d); } }
        return TRUE;
    }
    if (errno == EXDEV && (flags & MOVEFILE_COPY_ALLOWED) && copy_file(f, t, FALSE)) { unlink(f); return TRUE; }
    return fail_errno();
}

BOOL MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags)
{
    char f[PATH_MAX], t[PATH_MAX];
    if (!w32_path_resolve(from, f, sizeof f) || !to || !w32_path_resolve(to, t, sizeof t)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return move_file(f, t, flags);
}

BOOL MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags)
{
    char f[PATH_MAX], t[PATH_MAX];
    if (!w32_path_resolve_w(from, f, sizeof f) || !to || !w32_path_resolve_w(to, t, sizeof t)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return move_file(f, t, flags);
}

BOOL MoveFileW(LPCWSTR from, LPCWSTR to) { return MoveFileExW(from, to, MOVEFILE_COPY_ALLOWED); }

BOOL ReplaceFileW(LPCWSTR replaced, LPCWSTR replacement, LPCWSTR backup, DWORD flags, void *a, void *b)
{
    (void)flags; (void)a; (void)b;
    if (backup && !CopyFileW(replaced, backup, FALSE)) return FALSE;
    return MoveFileExW(replacement, replaced, MOVEFILE_REPLACE_EXISTING);
}

/* ---- Finding files ------------------------------------------------------------------------------------------- */
typedef struct {
    uint32_t magic;
    DIR *dir;
    char folder[PATH_MAX];
    char pattern[NAME_MAX + 1];
} find_state;
#define FIND_MAGIC 0x46494E44u

static int find_next(find_state *f, WIN32_FIND_DATAA *a)
{
    struct dirent *e;
    while ((e = readdir(f->dir)) != NULL) {
        char full[PATH_MAX];
        struct stat st;
        if (fnmatch(f->pattern, e->d_name, FNM_CASEFOLD | FNM_PERIOD) != 0
            && strcmp(f->pattern, "*") && strcmp(f->pattern, "*.*"))
            continue;
        snprintf(full, sizeof full, "%s/%s", f->folder, e->d_name);
        if (stat(full, &st) != 0) continue;
        memset(a, 0, sizeof *a);
        a->dwFileAttributes = attributes_of(&st, e->d_name);
        a->ftCreationTime = ft_from_timespec(st.st_ctim);
        a->ftLastAccessTime = ft_from_timespec(st.st_atim);
        a->ftLastWriteTime = ft_from_timespec(st.st_mtim);
        a->nFileSizeHigh = (DWORD)((uint64_t)st.st_size >> 32);
        a->nFileSizeLow = (DWORD)st.st_size;
        snprintf(a->cFileName, sizeof a->cFileName, "%s", e->d_name);
        return 1;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return 0;
}

HANDLE FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data)
{
    char resolved[PATH_MAX], *slash;
    find_state *f;
    if (!pattern || !data) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    f = (find_state *)calloc(1, sizeof *f);
    f->magic = FIND_MAGIC;
    w32_path_resolve(pattern, resolved, sizeof resolved);
    slash = strrchr(resolved, '/');
    if (slash) { *slash = 0; snprintf(f->folder, sizeof f->folder, "%s", slash == resolved ? "/" : resolved); snprintf(f->pattern, sizeof f->pattern, "%s", slash + 1); }
    else { strcpy(f->folder, "."); snprintf(f->pattern, sizeof f->pattern, "%s", resolved); }
    f->dir = opendir(f->folder);
    if (!f->dir) { DWORD e = errno == ENOENT ? ERROR_PATH_NOT_FOUND : w32_error_from_errno(errno); free(f); SetLastError(e); return INVALID_HANDLE_VALUE; }
    if (!find_next(f, data)) { closedir(f->dir); free(f); SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    return (HANDLE)f;
}

BOOL FindNextFileA(HANDLE h, LPWIN32_FIND_DATAA data)
{
    find_state *f = (find_state *)h;
    if (!f || f == INVALID_HANDLE_VALUE || f->magic != FIND_MAGIC) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return find_next(f, data);
}

static void find_to_wide(const WIN32_FIND_DATAA *a, WIN32_FIND_DATAW *w)
{
    memset(w, 0, sizeof *w);
    w->dwFileAttributes = a->dwFileAttributes;
    w->ftCreationTime = a->ftCreationTime; w->ftLastAccessTime = a->ftLastAccessTime; w->ftLastWriteTime = a->ftLastWriteTime;
    w->nFileSizeHigh = a->nFileSizeHigh; w->nFileSizeLow = a->nFileSizeLow;
    w32_path_to_wide(a->cFileName, w->cFileName, MAX_PATH);
}

HANDLE FindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW data)
{
    char p[PATH_MAX];
    WIN32_FIND_DATAA a;
    HANDLE h;
    if (!utf8_from_wide(pattern, p, sizeof p) || !data) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    h = FindFirstFileA(p, &a);
    if (h != INVALID_HANDLE_VALUE) find_to_wide(&a, data);
    return h;
}

BOOL FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW data)
{
    WIN32_FIND_DATAA a;
    if (!FindNextFileA(h, &a)) return FALSE;
    find_to_wide(&a, data);
    return TRUE;
}

BOOL FindClose(HANDLE h)
{
    find_state *f = (find_state *)h;
    if (!f || f == INVALID_HANDLE_VALUE || f->magic != FIND_MAGIC) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    f->magic = 0;
    closedir(f->dir);
    free(f);
    return TRUE;
}

/* ---- Volumes and the current folder ------------------------------------------------------------------------- */
static BOOL disk_space(const char *utf8, PULARGE_INTEGER avail, PULARGE_INTEGER total, PULARGE_INTEGER free_)
{
    char p[PATH_MAX];
    struct statvfs v;
    if (!w32_path_resolve(utf8 && *utf8 ? utf8 : ".", p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    /* A path that does not exist yet (an install folder about to be made): its nearest existing parent. */
    while (statvfs(p, &v) != 0) {
        char *slash = strrchr(p, '/');
        if (!slash || slash == p) { if (statvfs("/", &v) != 0) return fail_errno(); break; }
        *slash = 0;
    }
    if (avail) avail->QuadPart = (ULONGLONG)v.f_bavail * v.f_frsize;
    if (total) total->QuadPart = (ULONGLONG)v.f_blocks * v.f_frsize;
    if (free_) free_->QuadPart = (ULONGLONG)v.f_bfree * v.f_frsize;
    return TRUE;
}

BOOL GetDiskFreeSpaceExA(LPCSTR path, PULARGE_INTEGER avail, PULARGE_INTEGER total, PULARGE_INTEGER free_)
{
    return disk_space(path, avail, total, free_);
}

BOOL GetDiskFreeSpaceExW(LPCWSTR path, PULARGE_INTEGER avail, PULARGE_INTEGER total, PULARGE_INTEGER free_)
{
    char p[PATH_MAX];
    if (path && !utf8_from_wide(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return disk_space(path ? p : NULL, avail, total, free_);
}

BOOL GetVolumePathNameW(LPCWSTR path, LPWSTR out, DWORD count)
{
    (void)path;
    /* One namespace: the root. */
    if (count < 4) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    out[0] = L'Z'; out[1] = L':'; out[2] = L'\\'; out[3] = 0;
    return TRUE;
}

UINT GetDriveTypeW(LPCWSTR root) { (void)root; return DRIVE_FIXED; }

DWORD GetFullPathNameA(LPCSTR path, DWORD count, LPSTR out, LPSTR *file_part)
{
    char p[PATH_MAX], full[PATH_MAX];
    size_t n;
    if (!path || !w32_path_resolve(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    if (p[0] == '/') snprintf(full, sizeof full, "%s", p);
    else { char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) cwd[0] = 0; snprintf(full, sizeof full, "%s/%s", cwd, p); }
    {
        char win[PATH_MAX + 8];
        if (!w32_path_to_windows(full, win, sizeof win)) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return 0; }
        n = strlen(win);
        if (!out || count <= n) return (DWORD)(n + 1);
        memcpy(out, win, n + 1);
    }
    if (file_part) { char *s = strrchr(out, '\\'); *file_part = s ? s + 1 : out; }
    return (DWORD)n;
}

DWORD GetFullPathNameW(LPCWSTR path, DWORD count, LPWSTR out, LPWSTR *file_part)
{
    char p[PATH_MAX], full[PATH_MAX];
    wchar_t wide[PATH_MAX];
    size_t n;
    if (!utf8_from_wide(path, p, sizeof p) || !GetFullPathNameA(p, sizeof full, full, NULL)) return 0;
    n = (size_t)MultiByteToWideChar(CP_UTF8, 0, full, -1, wide, PATH_MAX);
    n = n ? n - 1 : 0;
    if (!out || count <= n) return (DWORD)(n + 1);
    wmemcpy(out, wide, n + 1);
    if (file_part) { wchar_t *s = wcsrchr(out, L'\\'); *file_part = s ? s + 1 : out; }
    return (DWORD)n;
}

DWORD GetCurrentDirectoryW(DWORD count, LPWSTR out)
{
    char cwd[PATH_MAX];
    wchar_t wide[PATH_MAX];
    size_t n;
    if (!getcwd(cwd, sizeof cwd)) return 0;
    n = w32_path_to_wide(cwd, wide, PATH_MAX);
    if (!out || count <= n) return (DWORD)(n + 1);
    wmemcpy(out, wide, n + 1);
    return (DWORD)n;
}

BOOL SetCurrentDirectoryW(LPCWSTR path)
{
    char p[PATH_MAX];
    if (!w32_path_resolve_w(path, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (chdir(p) != 0) return fail_errno();
    return TRUE;
}

DWORD GetTempPathW(DWORD count, LPWSTR out)
{
    char tmp[PATH_MAX];
    wchar_t wide[PATH_MAX];
    size_t n;
    if (!GetTempPathA(sizeof tmp, tmp)) return 0;
    n = w32_path_to_wide(tmp, wide, PATH_MAX);
    if (!out || count <= n) return (DWORD)(n + 1);
    wmemcpy(out, wide, n + 1);
    return (DWORD)n;
}

/* ---- INI files ----------------------------------------------------------------------------------------------- */
/* The Windows profile functions, on a plain INI file: sections and keys without regard to case, ';' comments, values
 * trimmed. Writes rewrite the file. Small files only, which is what they are. */
static pthread_mutex_t s_ini_lock = PTHREAD_MUTEX_INITIALIZER;

static char *ini_read_all(const char *file, size_t *len)
{
    char p[PATH_MAX];
    FILE *f;
    char *buf;
    long n;
    if (!w32_path_resolve(file, p, sizeof p) || !(f = fopen(p, "rb"))) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)n + 1);
    n = (long)fread(buf, 1, (size_t)n, f);
    buf[n] = 0;
    fclose(f);
    if (len) *len = (size_t)n;
    return buf;
}

static void trim(char **s, char **e)
{
    while (*s < *e && (**s == ' ' || **s == '\t')) (*s)++;
    while (*e > *s && ((*e)[-1] == ' ' || (*e)[-1] == '\t' || (*e)[-1] == '\r')) (*e)--;
}

/* Finds [section] key; *vs..*ve is the value. With key NULL, lists the keys of the section into out. */
static int ini_find(const char *text, const char *section, const char *key, const char **vs, const char **ve)
{
    const char *line = text;
    int in = 0;
    while (line && *line) {
        const char *end = strchr(line, '\n');
        char *s = (char *)line, *e = (char *)(end ? end : line + strlen(line));
        trim(&s, &e);
        if (s < e && *s == '[') {
            char *close = memchr(s, ']', (size_t)(e - s));
            in = close && (size_t)(close - s - 1) == strlen(section) && !strncasecmp(s + 1, section, strlen(section));
        } else if (in && s < e && *s != ';' && *s != '#') {
            char *eq = memchr(s, '=', (size_t)(e - s));
            if (eq) {
                char *ks = s, *ke = eq;
                trim(&ks, &ke);
                if ((size_t)(ke - ks) == strlen(key) && !strncasecmp(ks, key, (size_t)(ke - ks))) {
                    char *v = eq + 1, *ve2 = e;
                    trim(&v, &ve2);
                    if (ve2 - v >= 2 && *v == '"' && ve2[-1] == '"') { v++; ve2--; }
                    *vs = v; *ve = ve2;
                    return 1;
                }
            }
        }
        line = end ? end + 1 : NULL;
    }
    return 0;
}

DWORD GetPrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR file)
{
    const char *vs = NULL, *ve = NULL, *src;
    size_t n;
    char *text;
    if (!out || !size) return 0;
    pthread_mutex_lock(&s_ini_lock);
    text = (section && key && file) ? ini_read_all(file, NULL) : NULL;
    if (text && ini_find(text, section, key, &vs, &ve)) { src = vs; n = (size_t)(ve - vs); }
    else { src = def ? def : ""; n = strlen(src); }
    if (n >= size) n = size - 1;
    memcpy(out, src, n);
    out[n] = 0;
    free(text);
    pthread_mutex_unlock(&s_ini_lock);
    return (DWORD)n;
}

UINT GetPrivateProfileIntA(LPCSTR section, LPCSTR key, INT def, LPCSTR file)
{
    char v[64];
    if (!GetPrivateProfileStringA(section, key, "", v, sizeof v, file) || !v[0]) return (UINT)def;
    return (UINT)strtol(v, NULL, 0);
}

BOOL WritePrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value, LPCSTR file)
{
    char p[PATH_MAX];
    size_t len = 0;
    char *text, *out, *o;
    const char *line;
    int in = 0, done = 0, found_section = 0;
    FILE *f;
    if (!section || !file || !w32_path_resolve(file, p, sizeof p)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    pthread_mutex_lock(&s_ini_lock);
    text = ini_read_all(file, &len);
    if (!text) { text = strdup(""); len = 0; }
    out = o = (char *)malloc(len + strlen(section) + (key ? strlen(key) : 0) + (value ? strlen(value) : 0) + 16);
    for (line = text; *line;) {
        const char *end = strchr(line, '\n');
        size_t ll = end ? (size_t)(end - line + 1) : strlen(line);
        char *s = (char *)line, *e = (char *)line + (end ? (size_t)(end - line) : ll);
        int keep = 1;
        trim(&s, &e);
        if (s < e && *s == '[') {
            if (in && !done && key && value) { o += sprintf(o, "%s=%s\n", key, value); done = 1; }
            char *close = memchr(s, ']', (size_t)(e - s));
            in = close && (size_t)(close - s - 1) == strlen(section) && !strncasecmp(s + 1, section, strlen(section));
            if (in) found_section = 1;
            if (in && !key) keep = 0;
        } else if (in) {
            if (!key) keep = 0;
            else {
                char *eq = memchr(s, '=', (size_t)(e - s));
                if (eq) {
                    char *ks = s, *ke = eq;
                    trim(&ks, &ke);
                    if ((size_t)(ke - ks) == strlen(key) && !strncasecmp(ks, key, (size_t)(ke - ks))) {
                        keep = 0;
                        if (value && !done) { o += sprintf(o, "%s=%s\n", key, value); done = 1; }
                    }
                }
            }
        }
        if (keep) { memcpy(o, line, ll); o += ll; if (!end) *o++ = '\n'; }
        line += ll;
    }
    if (key && value && !done) {
        if (!found_section) o += sprintf(o, "[%s]\n", section);
        else if (in) {} /* the section was last: append to it */
        o += sprintf(o, "%s=%s\n", key, value);
    }
    *o = 0;
    f = fopen(p, "wb");
    if (f) { fwrite(out, 1, (size_t)(o - out), f); fclose(f); }
    free(out);
    free(text);
    pthread_mutex_unlock(&s_ini_lock);
    if (!f) return fail_errno();
    return TRUE;
}

static char *dup_utf8(LPCWSTR w)
{
    char buf[PATH_MAX];
    return (w && utf8_from_wide(w, buf, sizeof buf)) ? strdup(buf) : NULL;
}

DWORD GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD size, LPCWSTR file)
{
    char *s = dup_utf8(section), *k = dup_utf8(key), *d = dup_utf8(def), *f = dup_utf8(file);
    char value[4096];
    DWORD n;
    GetPrivateProfileStringA(s, k, d ? d : "", value, sizeof value, f);
    n = (DWORD)MultiByteToWideChar(CP_UTF8, 0, value, -1, out, (int)size);
    if (!n && size) { out[size - 1] = 0; n = size; }
    free(s); free(k); free(d); free(f);
    return n ? n - 1 : 0;
}

UINT GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, INT def, LPCWSTR file)
{
    char *s = dup_utf8(section), *k = dup_utf8(key), *f = dup_utf8(file);
    UINT v = GetPrivateProfileIntA(s, k, def, f);
    free(s); free(k); free(f);
    return v;
}

BOOL WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file)
{
    char *s = dup_utf8(section), *k = dup_utf8(key), *v = dup_utf8(value), *f = dup_utf8(file);
    BOOL ok = WritePrivateProfileStringA(s, k, v, f);
    free(s); free(k); free(v); free(f);
    return ok;
}

/* ---- UTF-16 text ----------------------------------------------------------------------------------------------- */
int w32_MultiByteToUtf16(UINT cp, DWORD flags, const char *src, int len, uint16_t *dst, int count)
{
    const unsigned char *s = (const unsigned char *)src;
    size_t n, i = 0;
    int out = 0;
    (void)flags;
    if (!src || count < 0) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    n = len < 0 ? strlen(src) + 1 : (size_t)len;
    while (i < n) {
        uint32_t c = s[i++];
        if (cp == CP_UTF8 && c >= 0x80) {
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            c &= more == 3 ? 0x07 : more == 2 ? 0x0F : 0x1F;
            if (!more) c = 0xFFFD;
            while (more-- && i < n && (s[i] & 0xC0) == 0x80) c = (c << 6) | (s[i++] & 0x3F);
        }
        if (c >= 0x10000) {
            if (count) {
                if (out + 2 > count) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
                dst[out] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10));
                dst[out + 1] = (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
            }
            out += 2;
        } else {
            if (count) {
                if (out + 1 > count) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
                dst[out] = (uint16_t)c;
            }
            out++;
        }
    }
    return out;
}

int w32_Utf16ToMultiByte(UINT cp, DWORD flags, const uint16_t *src, int len, char *dst, int size,
                         const char *default_char, BOOL *used_default)
{
    size_t n = 0, i = 0;
    int out = 0;
    (void)flags;
    if (used_default) *used_default = FALSE;
    if (!src || size < 0) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    if (len < 0) { while (src[n]) n++; n++; } else n = (size_t)len;
    while (i < n) {
        uint32_t c = src[i++];
        char buf[4];
        int k = 0;
        if (c >= 0xD800 && c < 0xDC00 && i < n && src[i] >= 0xDC00 && src[i] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (src[i++] - 0xDC00);
        if (cp == CP_UTF8) {
            if (c < 0x80) buf[k++] = (char)c;
            else if (c < 0x800) { buf[k++] = (char)(0xC0 | c >> 6); buf[k++] = (char)(0x80 | (c & 0x3F)); }
            else if (c < 0x10000) { buf[k++] = (char)(0xE0 | c >> 12); buf[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
            else { buf[k++] = (char)(0xF0 | c >> 18); buf[k++] = (char)(0x80 | ((c >> 12) & 0x3F)); buf[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
        } else if (c < 0x100) buf[k++] = (char)c;
        else { buf[k++] = default_char ? *default_char : '?'; if (used_default) *used_default = TRUE; }
        if (size) {
            if (out + k > size) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
            memcpy(dst + out, buf, (size_t)k);
        }
        out += k;
    }
    return out;
}
