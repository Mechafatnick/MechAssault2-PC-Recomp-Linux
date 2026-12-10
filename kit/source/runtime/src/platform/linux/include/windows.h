/* <windows.h> on Linux: DXVK's Win32 types with the toolkit's additions (xbox_winnt_dxvk.h), the platform layer's
 * Win32 functions (win32_compat.h, the toolkit's POSIX implementation of the host primitives), and what this port
 * adds on top of them (win32_host.h). MSVC's language extensions come in through msvc_compat.h, force-included
 * ahead of every unit. DXVK's own headers include this one for their Win32 types. */
#ifndef MA2_LINUX_WINDOWS_H
#define MA2_LINUX_WINDOWS_H
#include "../msvc_compat.h"
#include "../../xbox_winnt.h"
#include "../win32_host.h"
#include "../win32_host_window.h"
#endif
