/* win32_host.h -- the Win32 this port's PC layer uses beyond the toolkit's platform layer (win32_compat.h).
 *
 * win32_compat.h is the generic host primitives the Xbox kernel needs (threads, events, memory, files by handle).
 * The PC layer on top of it -- the kernel's file and path code, settings, logs, saves, the window, the shell -- uses
 * more of Windows: wide-character paths, file information classes, known folders, the process's own file name,
 * processor topology. Declared here, implemented in win32_host.c (files, system) and win32_host_window.c (the window
 * and input, on SDL3).
 *
 * Wide characters: WCHAR is wchar_t, 32-bit (xbox_winnt_dxvk.h). The W functions convert to UTF-8 at the system call.
 * Paths: Windows form is accepted everywhere (w32_path_resolve). */
#ifndef MA2_WIN32_HOST_H
#define MA2_WIN32_HOST_H
#if !defined(_WIN32)
#include <wchar.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Paths --------------------------------------------------------------------------------------------------- */
/* A host path in Windows or Linux form -> a Linux path: UTF-8, '/' separators, "Z:" (Wine's root) dropped, and each
 * existing component matched without regard to case. Components that do not exist yet are kept as written (a file
 * about to be created). Returns out, or NULL when it does not fit. */
char *w32_path_resolve(const char *in, char *out, size_t size);
char *w32_path_resolve_w(const wchar_t *in, char *out, size_t size);
/* A Linux path -> the Windows form handed back to the Windows code (GetModuleFileName, GetFullPathName, known
 * folders...): "/home/<user>/ma2" becomes "Z:\\home\\<user>\\ma2", as under Wine, so code that splits paths at '\\' or
 * looks for a drive works unchanged, and w32_path_resolve takes it straight back. */
char *w32_path_to_windows(const char *in, char *out, size_t size);
/* Defined (= 1) by a program that wants Linux paths back instead of Windows' (see win32_host.c). */
extern const int w32_posix_paths __attribute__((weak));
size_t w32_path_to_wide(const char *in, wchar_t *out, size_t count);

/* ---- UTF-16 text (the guest's), whatever the host's wchar_t ------------------------------------------------- */
/* MultiByteToWideChar / WideCharToMultiByte with 16-bit units: CP_UTF8 converts UTF-8 (surrogate pairs above the
 * BMP); every other code page is taken as Latin-1. Same arguments and results as the Windows functions. */
int w32_MultiByteToUtf16(UINT cp, DWORD flags, const char *src, int len, uint16_t *dst, int count);
int w32_Utf16ToMultiByte(UINT cp, DWORD flags, const uint16_t *src, int len, char *dst, int size,
                         const char *default_char, BOOL *used_default);

/* ---- Error codes and constants the PC layer uses -------------------------------------------------------------- */
#ifndef ERROR_LOCK_VIOLATION
#define ERROR_LOCK_VIOLATION          33u
#endif
#define ERROR_BAD_PATHNAME            161u
#define ERROR_MOD_NOT_FOUND           126u
#define ERROR_PROC_NOT_FOUND          127u
#define ERROR_NOT_SAME_DEVICE         17u
#define ERROR_NOT_FOUND               1168u
#define ERROR_RESOURCE_NAME_NOT_FOUND 1814u
#define ERROR_NEGATIVE_SEEK           131u
#define INVALID_SET_FILE_POINTER      ((DWORD)-1)
#define ERROR_FILENAME_EXCED_RANGE    206u
#define ERROR_WRITE_FAULT             29u
#define ERROR_NOT_READY               21u
#define ERROR_HANDLE_DISK_FULL        39u
#define ERROR_BROKEN_PIPE             109u
#define ERROR_INVALID_DATA            13u
#define ERROR_TOO_MANY_OPEN_FILES     4u
#define ERROR_ARITHMETIC_OVERFLOW     534u
#define ERROR_OPERATION_ABORTED       995u
#define ERROR_TIMEOUT                 1460u
#define ERROR_INVALID_WINDOW_HANDLE   1400u
#define ERROR_CLASS_ALREADY_EXISTS    1410u
#define ERROR_ENVVAR_NOT_FOUND        203u
#define ERROR_PIPE_CONNECTED          535u
#define ERROR_NO_DATA                 232u
#define ERROR_WINHTTP_TIMEOUT         12002u
#define ERROR_WINHTTP_NAME_NOT_RESOLVED 12007u
#define ERROR_WINHTTP_CANNOT_CONNECT  12029u
#define ERROR_WINHTTP_SECURE_FAILURE  12175u
#ifndef HRESULT_FROM_WIN32
#define HRESULT_FROM_WIN32(x) ((HRESULT)(x) <= 0 ? ((HRESULT)(x)) : ((HRESULT)(((x) & 0x0000FFFF) | (7 << 16) | 0x80000000)))
#endif
#ifndef SUCCEEDED
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr)    (((HRESULT)(hr)) < 0)
#endif
#ifndef E_UNEXPECTED
#define E_UNEXPECTED   ((HRESULT)0x8000FFFFL)
#endif
#ifndef E_ABORT
#define E_ABORT        ((HRESULT)0x80004004L)
#endif
#ifndef E_ACCESSDENIED
#define E_ACCESSDENIED ((HRESULT)0x80070005L)
#endif
#ifndef E_PENDING
#define E_PENDING      ((HRESULT)0x8000000AL)
#endif
#ifndef E_HANDLE
#define E_HANDLE       ((HRESULT)0x80070006L)
#endif

#define MB_ERR_INVALID_CHARS          0x00000008u
#define MB_PRECOMPOSED                0x00000001u
#define MB_COMPOSITE                  0x00000002u
#define WC_NO_BEST_FIT_CHARS          0x00000400u
#define ANYSIZE_ARRAY                 1
#define WC_ERR_INVALID_CHARS          0x00000080u
#define WC_NO_BEST_FIT_CHARS          0x00000400u
#define CP_OEMCP                      1u

#define SYNCHRONIZE                   0x00100000u
#define STANDARD_RIGHTS_REQUIRED      0x000F0000u
#define TIMER_QUERY_STATE             0x0001u
#define TIMER_MODIFY_STATE            0x0002u
#define TIMER_ALL_ACCESS              (STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0x3u)
#define EVENT_ALL_ACCESS              (STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0x3u)
#define EVENT_MODIFY_STATE            0x0002u
#define THREAD_SUSPEND_RESUME         0x0002u
#define THREAD_GET_CONTEXT            0x0008u
#define THREAD_SET_CONTEXT            0x0010u
#define THREAD_QUERY_INFORMATION      0x0040u
#define THREAD_QUERY_LIMITED_INFORMATION 0x0800u
#define THREAD_SET_INFORMATION        0x0020u
#define THREAD_ALL_ACCESS             (STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xFFFFu)
#define PROCESS_QUERY_INFORMATION     0x0400u
#define PROCESS_QUERY_LIMITED_INFORMATION 0x1000u
#define PROCESS_VM_READ               0x0010u
#define PROCESS_TERMINATE             0x0001u
#define PROCESS_ALL_ACCESS            (STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xFFFFu)
#define CREATE_WAITABLE_TIMER_MANUAL_RESET    0x00000001u
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002u
#define CREATE_NO_WINDOW              0x08000000u
#define DETACHED_PROCESS              0x00000008u
#define CREATE_NEW_PROCESS_GROUP      0x00000200u
#define CREATE_UNICODE_ENVIRONMENT    0x00000400u
#define NORMAL_PRIORITY_CLASS         0x00000020u
#define BELOW_NORMAL_PRIORITY_CLASS   0x00004000u
#define IDLE_PRIORITY_CLASS           0x00000040u
#define HIGH_PRIORITY_CLASS           0x00000080u
#define STILL_ACTIVE                  259u

#ifndef FILE_READ_DATA
#define FILE_READ_DATA        0x0001u
#define FILE_LIST_DIRECTORY   0x0001u
#define FILE_WRITE_DATA       0x0002u
#define FILE_ADD_FILE         0x0002u
#define FILE_APPEND_DATA      0x0004u
#define FILE_READ_EA          0x0008u
#define FILE_WRITE_EA         0x0010u
#ifndef WRITE_DAC
#define WRITE_DAC 0x00040000
#endif
#ifndef WRITE_OWNER
#define WRITE_OWNER 0x00080000
#endif
#ifndef MAXIMUM_ALLOWED
#define MAXIMUM_ALLOWED 0x02000000
#endif
#define FILE_EXECUTE          0x0020u
#define FILE_READ_ATTRIBUTES  0x0080u
#define FILE_WRITE_ATTRIBUTES 0x0100u
#endif
/* ---- Files --------------------------------------------------------------------------------------------------- */
/* CreateFileA/W are win32_compat.h's declarations (win32_host.c's definitions). */
typedef struct _CREATEFILE2_EXTENDED_PARAMETERS {
    DWORD dwSize, dwFileAttributes, dwFileFlags, dwSecurityQosFlags; LPSECURITY_ATTRIBUTES lpSecurityAttributes;
    HANDLE hTemplateFile;
} CREATEFILE2_EXTENDED_PARAMETERS, *LPCREATEFILE2_EXTENDED_PARAMETERS;
HANDLE CreateFile2(LPCWSTR path, DWORD access, DWORD share, DWORD disposition, LPCREATEFILE2_EXTENDED_PARAMETERS ext);
#define FILE_BEGIN                    0u
#define FILE_CURRENT                  1u
#define FILE_END                      2u
#define FILE_TYPE_UNKNOWN             0x0000u
#define FILE_TYPE_DISK                0x0001u
#define FILE_TYPE_CHAR                0x0002u
#define FILE_TYPE_PIPE                0x0003u
#define FILE_FLAG_WRITE_THROUGH       0x80000000u
#define FILE_FLAG_OVERLAPPED          0x40000000u
#define FILE_FLAG_NO_BUFFERING        0x20000000u
#define FILE_FLAG_RANDOM_ACCESS       0x10000000u
#define FILE_FLAG_SEQUENTIAL_SCAN     0x08000000u
#define FILE_FLAG_DELETE_ON_CLOSE     0x04000000u
#define FILE_FLAG_FIRST_PIPE_INSTANCE 0x00080000u
#define FILE_ATTRIBUTE_TEMPORARY      0x00000100u
#define FILE_ATTRIBUTE_REPARSE_POINT  0x00000400u
#define FILE_ATTRIBUTE_OFFLINE        0x00001000u
#define FILE_WRITE_ATTRIBUTES         0x0100u
#define FILE_READ_ATTRIBUTES          0x0080u
#define DELETE                        0x00010000u
#define FILE_NAME_NORMALIZED          0x0u
#define FILE_NAME_OPENED              0x8u
#define VOLUME_NAME_DOS               0x0u
#define VOLUME_NAME_NONE              0x4u
#define MOVEFILE_REPLACE_EXISTING     0x00000001u
#define MOVEFILE_COPY_ALLOWED         0x00000002u
#define MOVEFILE_WRITE_THROUGH        0x00000008u
#define COPY_FILE_FAIL_IF_EXISTS      0x00000001u
#define DRIVE_FIXED                   3u

typedef struct _OVERLAPPED {
    ULONG_PTR Internal;
    ULONG_PTR InternalHigh;
    union {
        struct { DWORD Offset; DWORD OffsetHigh; };
        PVOID Pointer;
    };
    HANDLE hEvent;
} OVERLAPPED, *LPOVERLAPPED;
#define HasOverlappedIoCompleted(o) (((DWORD)(o)->Internal) != (DWORD)0x00000103L)
typedef VOID (WINAPI *LPOVERLAPPED_COMPLETION_ROUTINE)(DWORD, DWORD, LPOVERLAPPED);

typedef struct _WIN32_FIND_DATAW {
    DWORD    dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD    nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    WCHAR    cFileName[MAX_PATH];
    WCHAR    cAlternateFileName[14];
} WIN32_FIND_DATAW, *PWIN32_FIND_DATAW, *LPWIN32_FIND_DATAW;
typedef struct _WIN32_FIND_DATAA {
    DWORD    dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD    nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    CHAR     cFileName[MAX_PATH];
    CHAR     cAlternateFileName[14];
} WIN32_FIND_DATAA, *PWIN32_FIND_DATAA, *LPWIN32_FIND_DATAA;
typedef struct _WIN32_FILE_ATTRIBUTE_DATA {
    DWORD    dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD    nFileSizeHigh, nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA, *LPWIN32_FILE_ATTRIBUTE_DATA;
typedef enum _GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard, GetFileExMaxInfoLevel } GET_FILEEX_INFO_LEVELS;
typedef struct _BY_HANDLE_FILE_INFORMATION {
    DWORD    dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD    dwVolumeSerialNumber, nFileSizeHigh, nFileSizeLow, nNumberOfLinks, nFileIndexHigh, nFileIndexLow;
} BY_HANDLE_FILE_INFORMATION, *PBY_HANDLE_FILE_INFORMATION, *LPBY_HANDLE_FILE_INFORMATION;
typedef enum _FILE_INFO_BY_HANDLE_CLASS {
    FileBasicInfo = 0, FileStandardInfo = 1, FileNameInfo = 2, FileRenameInfo = 3, FileDispositionInfo = 4,
    FileAllocationInfo = 5, FileEndOfFileInfo = 6, FileStreamInfo = 7, FileStorageInfo = 16
} FILE_INFO_BY_HANDLE_CLASS;
typedef struct _FILE_BASIC_INFO {
    LARGE_INTEGER CreationTime, LastAccessTime, LastWriteTime, ChangeTime;
    DWORD FileAttributes;
} FILE_BASIC_INFO, *PFILE_BASIC_INFO;
typedef struct _FILE_STANDARD_INFO {
    LARGE_INTEGER AllocationSize, EndOfFile;
    DWORD NumberOfLinks;
    BOOLEAN DeletePending, Directory;
} FILE_STANDARD_INFO, *PFILE_STANDARD_INFO;
typedef struct _FILE_RENAME_INFO {
    union { BOOLEAN ReplaceIfExists; DWORD Flags; };
    HANDLE RootDirectory;
    DWORD FileNameLength;
    WCHAR FileName[1];
} FILE_RENAME_INFO, *PFILE_RENAME_INFO;
typedef struct _FILE_DISPOSITION_INFO { BOOLEAN DeleteFile; } FILE_DISPOSITION_INFO, *PFILE_DISPOSITION_INFO;
typedef struct _FILE_ALLOCATION_INFO { LARGE_INTEGER AllocationSize; } FILE_ALLOCATION_INFO, *PFILE_ALLOCATION_INFO;
typedef struct _FILE_END_OF_FILE_INFO { LARGE_INTEGER EndOfFile; } FILE_END_OF_FILE_INFO, *PFILE_END_OF_FILE_INFO;
typedef struct _FILE_STORAGE_INFO {
    ULONG LogicalBytesPerSector, PhysicalBytesPerSectorForAtomicity, PhysicalBytesPerSectorForPerformance,
          FileSystemEffectivePhysicalBytesPerSectorForAtomicity, Flags, ByteOffsetForSectorAlignment,
          ByteOffsetForPartitionAlignment;
} FILE_STORAGE_INFO, *PFILE_STORAGE_INFO;

BOOL   ReadFileEx(HANDLE h, LPVOID buf, DWORD len, LPOVERLAPPED o, LPOVERLAPPED_COMPLETION_ROUTINE done);
BOOL   GetOverlappedResult(HANDLE h, LPOVERLAPPED o, LPDWORD bytes, BOOL wait);
BOOL   CancelIoEx(HANDLE h, LPOVERLAPPED o);
BOOL   SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, PLARGE_INTEGER newpos, DWORD method);
DWORD  SetFilePointer(HANDLE h, LONG distance, PLONG high, DWORD method);
BOOL   SetEndOfFile(HANDLE h);
DWORD  GetFileType(HANDLE h);
BOOL   GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION info);
BOOL   GetFileInformationByHandleEx(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID info, DWORD size);
BOOL   SetFileInformationByHandle(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID info, DWORD size);
BOOL   SetFileTime(HANDLE h, const FILETIME *created, const FILETIME *accessed, const FILETIME *written);
BOOL   GetFileTime(HANDLE h, LPFILETIME created, LPFILETIME accessed, LPFILETIME written);
DWORD  GetFinalPathNameByHandleW(HANDLE h, LPWSTR out, DWORD count, DWORD flags);
DWORD  GetFinalPathNameByHandleA(HANDLE h, LPSTR out, DWORD count, DWORD flags);
HANDLE ReOpenFile(HANDLE h, DWORD access, DWORD share, DWORD flags);
BOOL   DeleteFileW(LPCWSTR path);
BOOL   CreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sa);
BOOL   RemoveDirectoryW(LPCWSTR path);
DWORD  GetFileAttributesW(LPCWSTR path);
BOOL   GetFileAttributesExW(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID info);
BOOL   GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID info);
BOOL   SetFileAttributesW(LPCWSTR path, DWORD attributes);
BOOL   SetFileAttributesA(LPCSTR path, DWORD attributes);
BOOL   MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags);
BOOL   MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags);
#define MoveFileEx MoveFileExW
BOOL   MoveFileW(LPCWSTR from, LPCWSTR to);
BOOL   CopyFileW(LPCWSTR from, LPCWSTR to, BOOL fail_if_exists);
BOOL   CopyFileA(LPCSTR from, LPCSTR to, BOOL fail_if_exists);
BOOL   CopyFileExA(LPCSTR from, LPCSTR to, void *progress, void *data, BOOL *cancel, DWORD flags);
BOOL   ReplaceFileW(LPCWSTR replaced, LPCWSTR replacement, LPCWSTR backup, DWORD flags, void *, void *);
HANDLE FindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW data);
BOOL   FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW data);
HANDLE FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data);
BOOL   FindNextFileA(HANDLE h, LPWIN32_FIND_DATAA data);
BOOL   FindClose(HANDLE h);
BOOL   GetDiskFreeSpaceExW(LPCWSTR path, PULARGE_INTEGER avail, PULARGE_INTEGER total, PULARGE_INTEGER free);
BOOL   GetDiskFreeSpaceExA(LPCSTR path, PULARGE_INTEGER avail, PULARGE_INTEGER total, PULARGE_INTEGER free);
BOOL   GetVolumePathNameW(LPCWSTR path, LPWSTR out, DWORD count);
UINT   GetDriveTypeW(LPCWSTR root);
DWORD  GetFullPathNameW(LPCWSTR path, DWORD count, LPWSTR out, LPWSTR *file_part);
DWORD  GetFullPathNameA(LPCSTR path, DWORD count, LPSTR out, LPSTR *file_part);
DWORD  GetCurrentDirectoryW(DWORD count, LPWSTR out);
BOOL   SetCurrentDirectoryW(LPCWSTR path);
DWORD  GetTempPathW(DWORD count, LPWSTR out);
LONG   CompareFileTime(const FILETIME *a, const FILETIME *b);
BOOL   FileTimeToSystemTime(const FILETIME *ft, LPSYSTEMTIME st);
BOOL   SystemTimeToFileTime(const SYSTEMTIME *st, LPFILETIME ft);
BOOL   FileTimeToLocalFileTime(const FILETIME *ft, LPFILETIME local);

/* ---- INI files ----------------------------------------------------------------------------------------------- */
DWORD  GetPrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR file);
DWORD  GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD size, LPCWSTR file);
UINT   GetPrivateProfileIntA(LPCSTR section, LPCSTR key, INT def, LPCSTR file);
UINT   GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, INT def, LPCWSTR file);
BOOL   WritePrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value, LPCSTR file);
BOOL   WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file);

/* ---- The process --------------------------------------------------------------------------------------------- */
DWORD  GetModuleFileNameW(HMODULE m, LPWSTR out, DWORD count);
DWORD  GetModuleFileNameA(HMODULE m, LPSTR out, DWORD count);
HMODULE GetModuleHandleW(LPCWSTR name);
HMODULE GetModuleHandleA(LPCSTR name);
#define GetModuleHandle GetModuleHandleA
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 0x00000002u
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS       0x00000004u
BOOL   GetModuleHandleExA(DWORD flags, LPCSTR name, HMODULE *out);
BOOL   GetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE *out);
#define LOAD_LIBRARY_SEARCH_SYSTEM32  0x00000800u
#define LOAD_LIBRARY_SEARCH_DEFAULT_DIRS 0x00001000u
HMODULE LoadLibraryA(LPCSTR name);
HMODULE LoadLibraryW(LPCWSTR name);
HMODULE LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags);
HMODULE LoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);
typedef intptr_t (*FARPROC)(void);
FARPROC GetProcAddress(HMODULE m, LPCSTR name);
BOOL   FreeLibrary(HMODULE m);
LPSTR  GetCommandLineA(void);
LPWSTR GetCommandLineW(void);
LPWSTR *CommandLineToArgvW(LPCWSTR cmd, int *argc);
HLOCAL LocalFree(HLOCAL p);
HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes);
HGLOBAL GlobalFree(HGLOBAL p);
LPVOID GlobalLock(HGLOBAL p);
BOOL   GlobalUnlock(HGLOBAL p);
#define GMEM_MOVEABLE 0x0002u
#define GMEM_ZEROINIT 0x0040u
#define GHND (GMEM_MOVEABLE | GMEM_ZEROINIT)
DWORD  GetEnvironmentVariableA(LPCSTR name, LPSTR out, DWORD size);
DWORD  GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD size);
BOOL   SetEnvironmentVariableA(LPCSTR name, LPCSTR value);
BOOL   SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value);
UINT   GetACP(void);
UINT   GetOEMCP(void);
BOOL   IsDBCSLeadByteEx(UINT cp, BYTE c);
#define CT_CTYPE1 0x00000001u
#define C1_UPPER  0x0001u
#define C1_LOWER  0x0002u
#define C1_DIGIT  0x0004u
#define C1_SPACE  0x0008u
#define C1_PUNCT  0x0010u
#define C1_CNTRL  0x0020u
#define C1_BLANK  0x0040u
#define C1_XDIGIT 0x0080u
#define C1_ALPHA  0x0100u
BOOL   GetStringTypeW(DWORD type, LPCWSTR s, int n, LPWORD out);
LPWSTR CharUpperW(LPWSTR s);
LPWSTR CharLowerW(LPWSTR s);
BOOL   IsTextUnicode(const VOID *buf, int size, LPINT result);
DWORD  GetProcessId(HANDLE process);
DWORD  GetThreadId(HANDLE thread);
BOOL   GetProcessTimes(HANDLE p, LPFILETIME created, LPFILETIME exited, LPFILETIME kernel, LPFILETIME user);
BOOL   GetThreadTimes(HANDLE t, LPFILETIME created, LPFILETIME exited, LPFILETIME kernel, LPFILETIME user);
BOOL   QueryThreadCycleTime(HANDLE t, PULONG64 cycles);
BOOL   QueryIdleProcessorCycleTime(PULONG size, PULONG64 cycles);
BOOL   SetThreadPriorityBoost(HANDLE t, BOOL disable);
BOOL   SetPriorityClass(HANDLE p, DWORD cls);
DWORD  GetPriorityClass(HANDLE p);
HANDLE OpenThread(DWORD access, BOOL inherit, DWORD id);
HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD id);
BOOL   GetExitCodeProcess(HANDLE p, LPDWORD code);
BOOL   TerminateProcess(HANDLE p, UINT code);
DWORD  SuspendThread(HANDLE t);
DWORD  ResumeThread(HANDLE t);
BOOL   QueryFullProcessImageNameW(HANDLE p, DWORD flags, LPWSTR out, PDWORD size);
VOID   FatalExit(int code);

/* Processes, for the report helper and the installer's hand-offs. */
typedef struct _STARTUPINFOW {
    DWORD cb; LPWSTR lpReserved, lpDesktop, lpTitle;
    DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    WORD wShowWindow, cbReserved2; LPBYTE lpReserved2;
    HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFOW, *LPSTARTUPINFOW;
typedef struct _PROCESS_INFORMATION {
    HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId;
} PROCESS_INFORMATION, *LPPROCESS_INFORMATION;
#define STARTF_USESHOWWINDOW 0x00000001u
#define STARTF_USESTDHANDLES 0x00000100u
BOOL   CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit,
                      DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi);
#define PIPE_ACCESS_INBOUND    0x00000001u
#define PIPE_ACCESS_OUTBOUND   0x00000002u
#define PIPE_ACCESS_DUPLEX     0x00000003u
#define PIPE_TYPE_BYTE         0x00000000u
#define PIPE_TYPE_MESSAGE      0x00000004u
#define PIPE_READMODE_BYTE     0x00000000u
#define PIPE_READMODE_MESSAGE  0x00000002u
#define PIPE_WAIT              0x00000000u
#define PIPE_NOWAIT            0x00000001u
#define PIPE_REJECT_REMOTE_CLIENTS 0x00000008u
#define PIPE_UNLIMITED_INSTANCES 255u
HANDLE CreateNamedPipeW(LPCWSTR name, DWORD open, DWORD mode, DWORD instances, DWORD out_size, DWORD in_size,
                        DWORD timeout, LPSECURITY_ATTRIBUTES sa);
BOOL   ConnectNamedPipe(HANDLE h, LPOVERLAPPED o);
BOOL   DisconnectNamedPipe(HANDLE h);
BOOL   PeekNamedPipe(HANDLE h, LPVOID buf, DWORD size, LPDWORD read, LPDWORD avail, LPDWORD left);
BOOL   CreatePipe(PHANDLE rd, PHANDLE wr, LPSECURITY_ATTRIBUTES sa, DWORD size);

/* Consoles and standard handles. */
#define STD_INPUT_HANDLE  ((DWORD)-10)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define STD_ERROR_HANDLE  ((DWORD)-12)
#define ATTACH_PARENT_PROCESS ((DWORD)-1)
HANDLE GetStdHandle(DWORD which);
BOOL   SetStdHandle(DWORD which, HANDLE h);
BOOL   AllocConsole(void);
BOOL   AttachConsole(DWORD pid);
BOOL   FreeConsole(void);
HWND   GetConsoleWindow(void);

/* ---- Processors and power ------------------------------------------------------------------------------------ */
#define ALL_PROCESSOR_GROUPS 0xFFFFu
typedef struct _PROCESSOR_NUMBER { WORD Group; BYTE Number; BYTE Reserved; } PROCESSOR_NUMBER, *PPROCESSOR_NUMBER;
typedef ULONG_PTR KAFFINITY;
typedef struct _GROUP_AFFINITY { KAFFINITY Mask; WORD Group; WORD Reserved[3]; } GROUP_AFFINITY, *PGROUP_AFFINITY;
DWORD  GetActiveProcessorCount(WORD group);
WORD   GetActiveProcessorGroupCount(void);
VOID   GetCurrentProcessorNumberEx(PPROCESSOR_NUMBER n);
DWORD  GetCurrentProcessorNumber(void);
BOOL   GetProcessAffinityMask(HANDLE p, PDWORD_PTR process, PDWORD_PTR system);
BOOL   SetProcessAffinityMask(HANDLE p, DWORD_PTR mask);
DWORD_PTR SetThreadAffinityMask(HANDLE t, DWORD_PTR mask);
BOOL   GetProcessGroupAffinity(HANDLE p, PUSHORT count, PUSHORT groups);
BOOL   SetThreadGroupAffinity(HANDLE t, const GROUP_AFFINITY *a, PGROUP_AFFINITY prev);
BOOL   GetThreadGroupAffinity(HANDLE t, PGROUP_AFFINITY a);
DWORD  SetThreadIdealProcessor(HANDLE t, DWORD n);
BOOL   SetThreadIdealProcessorEx(HANDLE t, PPROCESSOR_NUMBER ideal, PPROCESSOR_NUMBER prev);
/* CPU sets and the logical processor table: not on Linux. The callers fall back to the affinity mask. */
typedef enum _LOGICAL_PROCESSOR_RELATIONSHIP {
    RelationProcessorCore, RelationNumaNode, RelationCache, RelationProcessorPackage, RelationGroup,
    RelationProcessorDie, RelationNumaNodeEx, RelationProcessorModule, RelationAll = 0xffff
} LOGICAL_PROCESSOR_RELATIONSHIP;
typedef struct _PROCESSOR_RELATIONSHIP {
    BYTE Flags; BYTE EfficiencyClass; BYTE Reserved[20]; WORD GroupCount; GROUP_AFFINITY GroupMask[1];
} PROCESSOR_RELATIONSHIP;
typedef struct _SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX {
    LOGICAL_PROCESSOR_RELATIONSHIP Relationship;
    DWORD Size;
    union { PROCESSOR_RELATIONSHIP Processor; BYTE _pad[76]; };
} SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, *PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX;
#define LTP_PC_SMT 0x1
BOOL   GetLogicalProcessorInformationEx(LOGICAL_PROCESSOR_RELATIONSHIP rel,
                                        PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX buf, PDWORD length);
typedef enum _CPU_SET_INFORMATION_TYPE { CpuSetInformation } CPU_SET_INFORMATION_TYPE;
typedef struct _SYSTEM_CPU_SET_INFORMATION {
    DWORD Size; DWORD Type;
    union {
        struct {
            DWORD Id; WORD Group; BYTE LogicalProcessorIndex, CoreIndex, LastLevelCacheIndex, NumaNodeIndex,
                EfficiencyClass;
            union { BYTE AllFlags; struct { BYTE Parked : 1, Allocated : 1, AllocatedToTargetProcess : 1,
                RealTime : 1, ReservedFlags : 4; }; };
            union { DWORD Reserved; BYTE SchedulingClass; };
            DWORD64 AllocationTag;
        } CpuSet;
    };
} SYSTEM_CPU_SET_INFORMATION, *PSYSTEM_CPU_SET_INFORMATION;
BOOL   GetSystemCpuSetInformation(PSYSTEM_CPU_SET_INFORMATION info, ULONG length, PULONG returned,
                                  HANDLE process, ULONG flags);
BOOL   SetThreadSelectedCpuSets(HANDLE t, const ULONG *ids, ULONG count);
BOOL   SetProcessDefaultCpuSets(HANDLE p, const ULONG *ids, ULONG count);
typedef struct _SYSTEM_INFO {
    union { DWORD dwOemId; struct { WORD wProcessorArchitecture; WORD wReserved; }; };
    DWORD dwPageSize; LPVOID lpMinimumApplicationAddress, lpMaximumApplicationAddress; DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors, dwProcessorType, dwAllocationGranularity; WORD wProcessorLevel, wProcessorRevision;
} SYSTEM_INFO, *LPSYSTEM_INFO;
#define PROCESSOR_ARCHITECTURE_AMD64 9
VOID   GetSystemInfo(LPSYSTEM_INFO si);
VOID   GetNativeSystemInfo(LPSYSTEM_INFO si);
typedef struct _SYSTEM_POWER_STATUS {
    BYTE ACLineStatus, BatteryFlag, BatteryLifePercent, SystemStatusFlag;
    DWORD BatteryLifeTime, BatteryFullLifeTime;
} SYSTEM_POWER_STATUS, *LPSYSTEM_POWER_STATUS;
BOOL   GetSystemPowerStatus(LPSYSTEM_POWER_STATUS s);
typedef enum _PROCESS_INFORMATION_CLASS { ProcessMemoryPriority, ProcessPowerThrottling = 4 } PROCESS_INFORMATION_CLASS;
typedef enum _THREAD_INFORMATION_CLASS { ThreadMemoryPriority, ThreadAbsoluteCpuPriority, ThreadDynamicCodePolicy,
    ThreadPowerThrottling } THREAD_INFORMATION_CLASS;
typedef struct _PROCESS_POWER_THROTTLING_STATE { ULONG Version, ControlMask, StateMask; } PROCESS_POWER_THROTTLING_STATE;
typedef PROCESS_POWER_THROTTLING_STATE THREAD_POWER_THROTTLING_STATE;
#define PROCESS_POWER_THROTTLING_CURRENT_VERSION 1
#define PROCESS_POWER_THROTTLING_EXECUTION_SPEED 0x1
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#define THREAD_POWER_THROTTLING_CURRENT_VERSION 1
#define THREAD_POWER_THROTTLING_EXECUTION_SPEED 0x1
BOOL   SetProcessInformation(HANDLE p, PROCESS_INFORMATION_CLASS cls, LPVOID info, DWORD size);
BOOL   SetThreadInformation(HANDLE t, THREAD_INFORMATION_CLASS cls, LPVOID info, DWORD size);
/* Timer resolution and MMCSS: the Linux scheduler has neither. */
#define TIMERR_NOERROR 0u
UINT   timeBeginPeriod(UINT ms);
UINT   timeEndPeriod(UINT ms);
DWORD  timeGetTime(void);
typedef enum _AVRT_PRIORITY { AVRT_PRIORITY_VERYLOW = -2, AVRT_PRIORITY_LOW, AVRT_PRIORITY_NORMAL, AVRT_PRIORITY_HIGH,
    AVRT_PRIORITY_CRITICAL } AVRT_PRIORITY;
HANDLE AvSetMmThreadCharacteristicsW(LPCWSTR task, LPDWORD index);
BOOL   AvSetMmThreadPriority(HANDLE h, AVRT_PRIORITY p);
BOOL   AvRevertMmThreadCharacteristics(HANDLE h);

/* ---- Known folders and the shell ---------------------------------------------------------------------------- */
/* SHGetKnownFolderPath: the XDG directories. LocalAppData = $XDG_DATA_HOME, RoamingAppData = $XDG_CONFIG_HOME,
 * Documents = the XDG documents folder, Desktop, Downloads, the home folder. */
typedef GUID KNOWNFOLDERID;
#ifdef __cplusplus                       /* as the SDK: a reference in C++, a pointer in C (the same argument) */
typedef const GUID &REFKNOWNFOLDERID;
#else
typedef const GUID *REFKNOWNFOLDERID;
#endif
extern const GUID FOLDERID_LocalAppData, FOLDERID_RoamingAppData, FOLDERID_Documents, FOLDERID_Desktop,
    FOLDERID_Downloads, FOLDERID_Profile, FOLDERID_SavedGames, FOLDERID_Programs, FOLDERID_ProgramData,
    FOLDERID_LocalAppDataLow;
#define KF_FLAG_DEFAULT 0x00000000u
#define KF_FLAG_CREATE  0x00008000u
HRESULT SHGetKnownFolderPath(REFKNOWNFOLDERID id, DWORD flags, HANDLE token, PWSTR *out);
#define CSIDL_LOCAL_APPDATA 0x001c
#define CSIDL_APPDATA       0x001a
#define CSIDL_PERSONAL      0x0005
#define CSIDL_FLAG_CREATE   0x8000
#define SHGFP_TYPE_CURRENT  0
HRESULT SHGetFolderPathW(HWND w, int csidl, HANDLE token, DWORD flags, LPWSTR out);
HRESULT SHGetFolderPathA(HWND w, int csidl, HANDLE token, DWORD flags, LPSTR out);
VOID    CoTaskMemFree(LPVOID p);
LPVOID  CoTaskMemAlloc(SIZE_T n);
#define COINIT_APARTMENTTHREADED 0x2
#define COINIT_MULTITHREADED     0x0
#define COINIT_DISABLE_OLE1DDE   0x4
#define CLSCTX_ALL               0x17
#define CLSCTX_INPROC_SERVER     0x1
HRESULT CoInitializeEx(LPVOID reserved, DWORD flags);
HRESULT CoInitialize(LPVOID reserved);
VOID    CoUninitialize(void);
HRESULT CoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID iid, LPVOID *out);
#define SW_HIDE            0
#define SW_SHOWNORMAL      1
#define SW_NORMAL          1
#define SW_SHOWMINIMIZED   2
#define SW_SHOWMAXIMIZED   3
#define SW_MAXIMIZE        3
#define SW_SHOWNOACTIVATE  4
#define SW_SHOW            5
#define SW_MINIMIZE        6
#define SW_SHOWMINNOACTIVE 7
#define SW_SHOWNA          8
#define SW_RESTORE         9
#define SW_SHOWDEFAULT     10
#define SW_FORCEMINIMIZE   11
HINSTANCE ShellExecuteA(HWND w, LPCSTR op, LPCSTR file, LPCSTR params, LPCSTR dir, INT show);
HINSTANCE ShellExecuteW(HWND w, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, INT show);
UINT   GetWindowsDirectoryA(LPSTR out, UINT size);
UINT   GetSystemDirectoryW(LPWSTR out, UINT size);

/* ---- The C runtime's descriptors and handles ----------------------------------------------------------------------
 * A HANDLE for descriptor 0-2 is the standard handle; for any other, one wrapping that descriptor (kept per
 * descriptor). _open_osfhandle gives a descriptor that owns a copy of the handle's file and closes the handle. */
intptr_t _get_osfhandle(int fd);
int      _open_osfhandle(intptr_t handle, int flags);

/* ---- Synchronization beyond win32_compat.h ------------------------------------------------------------------ */
BOOLEAN TryAcquireSRWLockShared(PSRWLOCK lock);
BOOLEAN TryAcquireSRWLockExclusive(PSRWLOCK lock);
#define INIT_ONCE_CHECK_ONLY    0x00000001u
#define INIT_ONCE_ASYNC         0x00000002u
#define INIT_ONCE_INIT_FAILED   0x00000004u
/* Synchronous one-time initialization in two calls (InitOnceExecuteOnce's is win32_compat.h's). */
BOOL   InitOnceBeginInitialize(LPINIT_ONCE once, DWORD flags, PBOOL pending, LPVOID *context);
BOOL   InitOnceComplete(LPINIT_ONCE once, DWORD flags, LPVOID context);
#define CRITICAL_SECTION_NO_DEBUG_INFO 0x01000000u
BOOL   InitializeCriticalSectionEx(LPCRITICAL_SECTION cs, DWORD spin, DWORD flags);
#define CREATE_WAITABLE_TIMER_MANUAL_RESET    0x00000001u
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002u
#ifndef TIMER_ALL_ACCESS
#define TIMER_ALL_ACCESS 0x1F0003u
#endif
HANDLE CreateWaitableTimerExW(LPSECURITY_ATTRIBUTES sa, LPCWSTR name, DWORD flags, DWORD access);
int    SHCreateDirectoryExA(HWND w, LPCSTR path, const SECURITY_ATTRIBUTES *sa);
int    SHCreateDirectoryExW(HWND w, LPCWSTR path, const SECURITY_ATTRIBUTES *sa);

/* ---- Process memory (psapi) ------------------------------------------------------------------------------- */
typedef struct _PROCESS_MEMORY_COUNTERS {
    DWORD cb, PageFaultCount; SIZE_T PeakWorkingSetSize, WorkingSetSize, QuotaPeakPagedPoolUsage, QuotaPagedPoolUsage,
    QuotaPeakNonPagedPoolUsage, QuotaNonPagedPoolUsage, PagefileUsage, PeakPagefileUsage;
} PROCESS_MEMORY_COUNTERS, *PPROCESS_MEMORY_COUNTERS;
typedef struct _PROCESS_MEMORY_COUNTERS_EX {
    DWORD cb, PageFaultCount; SIZE_T PeakWorkingSetSize, WorkingSetSize, QuotaPeakPagedPoolUsage, QuotaPagedPoolUsage,
    QuotaPeakNonPagedPoolUsage, QuotaNonPagedPoolUsage, PagefileUsage, PeakPagefileUsage, PrivateUsage;
} PROCESS_MEMORY_COUNTERS_EX;
/* This process only (/proc/self/status): working set = resident, private = anonymous resident + swapped. */
BOOL   K32GetProcessMemoryInfo(HANDLE process, PPROCESS_MEMORY_COUNTERS counters, DWORD size);
#define GetProcessMemoryInfo K32GetProcessMemoryInfo

/* ---- Versions and modules ------------------------------------------------------------------------------------ */
typedef struct _OSVERSIONINFOW {
    DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; WCHAR szCSDVersion[128];
} OSVERSIONINFOW, *POSVERSIONINFOW, *LPOSVERSIONINFOW, RTL_OSVERSIONINFOW, *PRTL_OSVERSIONINFOW;
typedef struct _OSVERSIONINFOA {
    DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; CHAR szCSDVersion[128];
} OSVERSIONINFOA, *LPOSVERSIONINFOA;
typedef struct _OSVERSIONINFOEXW {
    DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; WCHAR szCSDVersion[128];
    WORD wServicePackMajor, wServicePackMinor, wSuiteMask; BYTE wProductType, wReserved;
} OSVERSIONINFOEXW, *LPOSVERSIONINFOEXW;
typedef OSVERSIONINFOEXW RTL_OSVERSIONINFOEXW, *PRTL_OSVERSIONINFOEXW;
#define VER_MINORVERSION     0x0000001u
#define VER_MAJORVERSION     0x0000002u
#define VER_BUILDNUMBER      0x0000004u
#define VER_EQUAL            1
#define VER_GREATER          2
#define VER_GREATER_EQUAL    3
ULONGLONG VerSetConditionMask(ULONGLONG mask, DWORD type, BYTE condition);
#define VER_SET_CONDITION(m, t, c) ((m) = VerSetConditionMask((m), (t), (c)))
#define THREAD_MODE_BACKGROUND_BEGIN 0x00010000
#define THREAD_MODE_BACKGROUND_END   0x00020000
#define DLL_PROCESS_DETACH 0
#define DLL_PROCESS_ATTACH 1
#define DLL_THREAD_ATTACH  2
#define DLL_THREAD_DETACH  3
#ifndef NTAPI
#define NTAPI
#endif
/* TLS callbacks are a PE feature: none runs here (exit work is done by atexit, as the callers also arrange). */
typedef VOID (NTAPI *PIMAGE_TLS_CALLBACK)(PVOID module, DWORD reason, PVOID reserved);
#ifndef RPC_E_CHANGED_MODE
#define RPC_E_CHANGED_MODE ((HRESULT)0x80010106L)
#endif

/* ---- Debugging ----------------------------------------------------------------------------------------------- */
BOOL   IsDebuggerPresent(void);
VOID   DebugBreak(void);

/* ---- Exceptions (win32_host_seh.c) -----------------------------------------------------------------------------
 * Vectored exception handlers run from the signal a fault raises (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP), with
 * the x64 CONTEXT filled from the signal's registers and written back when a handler continues execution: the MMIO
 * traps, the single-step watchpoints and the crash report work as on Windows. Debug registers cannot be set from a
 * signal: writes to Dr0-Dr7 are ignored. */
#define EXCEPTION_BREAKPOINT          0x80000003u
#define EXCEPTION_DATATYPE_MISALIGNMENT 0x80000002u
#define EXCEPTION_INT_OVERFLOW        0xC0000095u
#define EXCEPTION_PRIV_INSTRUCTION    0xC0000096u
#define EXCEPTION_IN_PAGE_ERROR       0xC0000006u
#define EXCEPTION_NONCONTINUABLE      0x1u
typedef LONG (WINAPI *PTOP_LEVEL_EXCEPTION_FILTER)(struct _EXCEPTION_POINTERS *info);
typedef PTOP_LEVEL_EXCEPTION_FILTER LPTOP_LEVEL_EXCEPTION_FILTER;
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter);
LONG   UnhandledExceptionFilter(struct _EXCEPTION_POINTERS *info);
PVOID  AddVectoredContinueHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler);
ULONG  RemoveVectoredContinueHandler(PVOID handle);
VOID   RtlCaptureContext(PCONTEXT context);
USHORT RtlCaptureStackBackTrace(ULONG skip, ULONG count, PVOID *frames, PULONG hash);
BOOL   SetThreadStackGuarantee(PULONG size);
/* Another thread's registers are not readable here: these fail, and the samplers that use them stop. */
BOOL   GetThreadContext(HANDLE thread, LPCONTEXT context);
BOOL   SetThreadContext(HANDLE thread, const CONTEXT *context);
typedef struct _RUNTIME_FUNCTION { DWORD BeginAddress, EndAddress, UnwindData; } RUNTIME_FUNCTION, *PRUNTIME_FUNCTION;
#define UNW_FLAG_NHANDLER 0x0
PRUNTIME_FUNCTION RtlLookupFunctionEntry(DWORD64 pc, PDWORD64 image_base, PVOID history);
PVOID  RtlVirtualUnwind(DWORD type, DWORD64 image_base, DWORD64 pc, PRUNTIME_FUNCTION fn, PCONTEXT context,
                        PVOID *handler_data, PDWORD64 establisher, PVOID pointers);

/* Toolhelp: no snapshots (INVALID_HANDLE_VALUE); the callers are diagnostics that check for it. */
#define TH32CS_SNAPPROCESS 0x00000002u
#define TH32CS_SNAPTHREAD  0x00000004u
#define TH32CS_SNAPMODULE  0x00000008u
typedef struct tagTHREADENTRY32 {
    DWORD dwSize, cntUsage, th32ThreadID, th32OwnerProcessID; LONG tpBasePri, tpDeltaPri; DWORD dwFlags;
} THREADENTRY32, *PTHREADENTRY32, *LPTHREADENTRY32;
HANDLE CreateToolhelp32Snapshot(DWORD flags, DWORD pid);
BOOL   Thread32First(HANDLE snap, LPTHREADENTRY32 entry);
BOOL   Thread32Next(HANDLE snap, LPTHREADENTRY32 entry);

/* PE image headers, for code that measures its own image (only under diagnostic switches; on Linux the module is an
 * ELF image and these are not read). */
typedef struct _IMAGE_DOS_HEADER {
    WORD e_magic, e_cblp, e_cp, e_crlc, e_cparhdr, e_minalloc, e_maxalloc, e_ss, e_sp, e_csum, e_ip, e_cs, e_lfarlc,
         e_ovno, e_res[4], e_oemid, e_oeminfo, e_res2[10];
    LONG e_lfanew;
} IMAGE_DOS_HEADER, *PIMAGE_DOS_HEADER;
typedef struct _IMAGE_FILE_HEADER {
    WORD Machine, NumberOfSections; DWORD TimeDateStamp, PointerToSymbolTable, NumberOfSymbols;
    WORD SizeOfOptionalHeader, Characteristics;
} IMAGE_FILE_HEADER;
typedef struct _IMAGE_DATA_DIRECTORY { DWORD VirtualAddress, Size; } IMAGE_DATA_DIRECTORY;
typedef struct _IMAGE_OPTIONAL_HEADER64 {
    WORD Magic; BYTE MajorLinkerVersion, MinorLinkerVersion; DWORD SizeOfCode, SizeOfInitializedData,
    SizeOfUninitializedData, AddressOfEntryPoint, BaseOfCode; uint64_t ImageBase; DWORD SectionAlignment,
    FileAlignment; WORD MajorOperatingSystemVersion, MinorOperatingSystemVersion, MajorImageVersion,
    MinorImageVersion, MajorSubsystemVersion, MinorSubsystemVersion; DWORD Win32VersionValue, SizeOfImage,
    SizeOfHeaders, CheckSum; WORD Subsystem, DllCharacteristics; uint64_t SizeOfStackReserve, SizeOfStackCommit,
    SizeOfHeapReserve, SizeOfHeapCommit; DWORD LoaderFlags, NumberOfRvaAndSizes; IMAGE_DATA_DIRECTORY DataDirectory[16];
} IMAGE_OPTIONAL_HEADER64;
typedef struct _IMAGE_NT_HEADERS64 {
    DWORD Signature; IMAGE_FILE_HEADER FileHeader; IMAGE_OPTIONAL_HEADER64 OptionalHeader;
} IMAGE_NT_HEADERS64, IMAGE_NT_HEADERS, *PIMAGE_NT_HEADERS;

/* bcrypt: SHA-256 hashing (the texture pack's content hashes). */
typedef void *BCRYPT_ALG_HANDLE, *BCRYPT_HASH_HANDLE;
#define BCRYPT_SHA256_ALGORITHM L"SHA256"
LONG   BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *alg, LPCWSTR id, LPCWSTR impl, ULONG flags);
LONG   BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE alg, ULONG flags);
LONG   BCryptCreateHash(BCRYPT_ALG_HANDLE alg, BCRYPT_HASH_HANDLE *hash, PUCHAR object, ULONG object_size,
                        PUCHAR secret, ULONG secret_size, ULONG flags);
LONG   BCryptHashData(BCRYPT_HASH_HANDLE hash, PUCHAR data, ULONG size, ULONG flags);
LONG   BCryptFinishHash(BCRYPT_HASH_HANDLE hash, PUCHAR out, ULONG size, ULONG flags);
LONG   BCryptDestroyHash(BCRYPT_HASH_HANDLE hash);

/* dbghelp: symbols from the dynamic symbol table (dladdr), no minidumps. */
typedef struct _SYMBOL_INFO {
    ULONG SizeOfStruct, TypeIndex; uint64_t Reserved[2]; ULONG Index, Size; uint64_t ModBase; ULONG Flags;
    uint64_t Value, Address; ULONG Register, Scope, Tag, NameLen, MaxNameLen; CHAR Name[1];
} SYMBOL_INFO, *PSYMBOL_INFO;
#define SYMOPT_UNDNAME        0x00000002u
#define SYMOPT_DEFERRED_LOADS 0x00000004u
#define SYMOPT_LOAD_LINES     0x00000010u
DWORD  SymSetOptions(DWORD options);
BOOL   SymInitialize(HANDLE process, PCSTR search_path, BOOL invade);
BOOL   SymCleanup(HANDLE process);
BOOL   SymFromAddr(HANDLE process, DWORD64 address, PDWORD64 displacement, PSYMBOL_INFO symbol);
typedef enum _MINIDUMP_TYPE { MiniDumpNormal = 0, MiniDumpWithDataSegs = 1, MiniDumpWithFullMemory = 2,
                              MiniDumpWithHandleData = 4, MiniDumpWithIndirectlyReferencedMemory = 0x40,
                              MiniDumpWithThreadInfo = 0x1000 } MINIDUMP_TYPE;
typedef struct _MINIDUMP_EXCEPTION_INFORMATION {
    DWORD ThreadId; struct _EXCEPTION_POINTERS *ExceptionPointers; BOOL ClientPointers;
} MINIDUMP_EXCEPTION_INFORMATION, *PMINIDUMP_EXCEPTION_INFORMATION;
BOOL   MiniDumpWriteDump(HANDLE process, DWORD pid, HANDLE file, MINIDUMP_TYPE type,
                         PMINIDUMP_EXCEPTION_INFORMATION exception, PVOID user_stream, PVOID callback);

/* ---- The rest of what the Scenario Editor uses (editor/CMakeLists.txt) -------------------------------------- */
#define SEM_FAILCRITICALERRORS 0x0001
#define SEM_NOGPFAULTERRORBOX 0x0002
#define SEM_NOOPENFILEERRORBOX 0x8000
UINT   SetErrorMode(UINT mode);
/* A folder whose Fonts\ holds the desktop's nearest faces under Windows' file names (segoeui.ttf, ...), made on first use
 * from fontconfig (fc-match): code that loads Windows' fonts from there gets Linux's. */
UINT   GetWindowsDirectoryW(LPWSTR out, UINT size);
wchar_t *_wgetenv(const wchar_t *name);
typedef void (*_invalid_parameter_handler)(const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t);
_invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler h);
#define _WRITE_ABORT_MSG 0x1
#define _CALL_REPORTFAULT 0x2
unsigned int _set_abort_behavior(unsigned int flags, unsigned int mask);
/* Named file mappings between processes are not shared on Linux yet (the editor's live session with the game). */
HANDLE OpenFileMappingW(DWORD access, BOOL inherit, LPCWSTR name);
typedef struct tagPROCESSENTRY32W {
    DWORD dwSize, cntUsage, th32ProcessID; ULONG_PTR th32DefaultHeapID; DWORD th32ModuleID, cntThreads, th32ParentProcessID;
    LONG pcPriClassBase; DWORD dwFlags; WCHAR szExeFile[MAX_PATH];
} PROCESSENTRY32W, *LPPROCESSENTRY32W;
BOOL   Process32FirstW(HANDLE snap, LPPROCESSENTRY32W entry);
BOOL   Process32NextW(HANDLE snap, LPPROCESSENTRY32W entry);
/* Security: no Windows accounts or ACLs. Asking for them fails, as on a system that has none. */
typedef void *PSECURITY_DESCRIPTOR;
typedef void *PSID;
typedef enum _TOKEN_INFORMATION_CLASS { TokenUser = 1 } TOKEN_INFORMATION_CLASS;
typedef struct _SID_AND_ATTRIBUTES { PSID Sid; DWORD Attributes; } SID_AND_ATTRIBUTES;
typedef struct _TOKEN_USER { SID_AND_ATTRIBUTES User; } TOKEN_USER, *PTOKEN_USER;
#define TOKEN_QUERY 0x0008
BOOL   OpenProcessToken(HANDLE process, DWORD access, PHANDLE token);
BOOL   GetTokenInformation(HANDLE token, TOKEN_INFORMATION_CLASS cls, LPVOID info, DWORD size, PDWORD needed);
BOOL   ConvertSidToStringSidW(PSID sid, LPWSTR *out);
BOOL   CancelSynchronousIo(HANDLE thread);
HANDLE OpenMutexW(DWORD access, BOOL inherit, LPCWSTR name);
/* A program's resources: its .rc's RCDATA, built into the program by its CMakeLists (w32_resources, a table the program
 * defines; see editor/CMakeLists.txt). FindResource looks there; a program without the table has none. */
typedef struct { WORD id, type; const unsigned char *data, *end; } W32Resource;
extern const W32Resource w32_resources[] __attribute__((weak));
typedef struct HRSRC__ *HRSRC;
HRSRC  FindResourceW(HMODULE module, LPCWSTR name, LPCWSTR type);
HRSRC  FindResourceA(HMODULE module, LPCSTR name, LPCSTR type);
HGLOBAL LoadResource(HMODULE module, HRSRC res);
LPVOID LockResource(HGLOBAL data);
DWORD  SizeofResource(HMODULE module, HRSRC res);

#ifdef __cplusplus
}
#include <exception>
using std::set_terminate;        /* MSVC's <eh.h> puts it in the global namespace */
#include <pthread.h>
/* std::thread::native_handle() is a pthread_t here, not a HANDLE: no blocking call of one is cancelled from outside. */
static inline BOOL CancelSynchronousIo(pthread_t thread) { (void)thread; return FALSE; }
#endif
#endif /* !_WIN32 */
#endif
