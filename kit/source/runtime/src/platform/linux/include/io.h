/* <io.h> on Linux: the C runtime's descriptor functions under their MSVC names. */
#ifndef MA2_LINUX_IO_H
#define MA2_LINUX_IO_H
#include <windows.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifndef _O_RDONLY
#define _O_RDONLY  O_RDONLY
#define _O_WRONLY  O_WRONLY
#define _O_RDWR    O_RDWR
#define _O_APPEND  O_APPEND
#define _O_CREAT   O_CREAT
#define _O_TRUNC   O_TRUNC
#define _O_EXCL    O_EXCL
#define _O_TEXT    0
#define _O_BINARY  0
#define _O_NOINHERIT O_CLOEXEC
#endif
#define _dup       dup
#define _dup2      dup2
#define _close     close
#define _write     write
#define _read      read
#define _lseek     lseek
#define _commit    fsync
#define _isatty    isatty
#define _access    access
#define _unlink    unlink
#endif
