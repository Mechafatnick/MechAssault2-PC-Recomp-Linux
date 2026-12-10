# Native Linux build (work in progress)

The game, its installer and the scenario editor as native Linux programs, built from the same sources as the Windows
release. Proton stays supported ([linux-proton.md](linux-proton.md)); this is the other route.

## The approach

The Windows code stays as it is. Linux gets a platform layer underneath it, in
`kit/source/runtime/src/platform/linux/`, so that a source file reads the same on both systems and a fix made on
Windows lands on Linux too. `#ifdef`s in shared files are kept to the places where Linux has to do something
different, and test `defined(_WIN32) || defined(MA2_LINUX)` where Windows code is the right code on Linux as well.

| Windows | Linux |
|:--|:--|
| MSVC's language extensions (`__declspec`, `_Interlocked*`, `__cpuid`, SAL, the `_s` CRT) | `platform/linux/msvc_compat.h`, force-included ahead of every unit |
| `<windows.h>` and the SDK headers | `platform/linux/include/`: DXVK's Win32 types (`xbox_winnt_dxvk.h`), the toolkit's POSIX primitives (`win32_compat.c`), and `win32_host.c` |
| Direct3D 11, DXGI | DXVK's native build (`libdxvk_d3d11.so`, `libdxvk_dxgi.so`), with SDL3 as its window system |
| `D3DCompile` | vkd3d-shader's HLSL compiler behind the same entry point |
| The Win32 window, its messages, raw input | `win32_host_window.c`: an SDL3 window that delivers the same `WM_*` messages to the game's window procedure |
| XAudio2 | SDL3 audio streams behind the XAudio2 interfaces the game uses |
| XInput | the game's SDL3 pad path (already used on Windows) |
| FFmpeg DLLs (cutscenes) | the system's FFmpeg (libavcodec, libavformat, libavutil, libswscale) |
| DbgHelp crash reports | backtrace with the guest function named from the symbol table |

### Wide characters

`wchar_t` is 32-bit on Linux. Host text (paths, settings, logs) stays `wchar_t` and `WCHAR` is `wchar_t` too (DXVK's
choice), so `L"..."` literals and the C library's `wcs*` functions agree with the code written for Windows. Guest text
is UTF-16 and is `XBOX_WCHAR` (`uint16_t`) at the places the kernel reads or writes it.

### Paths

The kernel keeps its Windows path code. Host paths in Windows form (`\` separators) are turned into Linux paths in
one place, `w32_path_resolve`: UTF-8, `/`, and each component matched without regard to case, as Windows matches it
and as the disc's file names expect.

### Generated code

The translated game code is exactly what the toolkit writes on Windows: the game patches (`kit/patches`) are matched
by line, so the lifter is not touched. It compiles with GCC or Clang with `-fno-strict-aliasing -fwrapv
-fno-delete-null-pointer-checks`.

## Checking

`tools/linux_check.py` compiles every unit on Linux and compares the failures with `tools/linux_baseline.json`. It
needs DXVK's headers: `-DMA2_DXVK_INCLUDE=<dxvk>/include/native`.

## Status

- [ ] The runtime and game layer compile (`linux_check.py`)
- [ ] The game links and runs from a disc
- [ ] The installer builds the game natively
- [ ] The installer's interface
- [ ] The scenario editor
