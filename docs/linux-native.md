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

## Installing from your disc

The installer runs on Linux as it is (`kit/installer/install.py`, Python 3.10 or newer) and does what it does on Windows:
it checks your disc image, translates the game program, applies the PC fixes and builds the game, here with the system's
GCC or Clang, CMake and Ninja.

```sh
python3 kit/installer/install.py --xiso "MechAssault 2.iso" --dest ~/Games/"MechAssault 2 Expanded" --shortcuts start,desktop
```

It needs the build programs and the development packages of SDL3 and FFmpeg. What is missing is named in one install
command for your distribution; on Ubuntu or Debian:

```sh
sudo apt install cmake ninja-build g++ pkg-config git meson glslang-tools bison flex python3-venv \
     libsdl3-dev libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev libvulkan1
```

Three libraries are fetched at pinned commits and built once for your user (`kit/installer/data/linux-deps.json`,
`~/.cache/MechAssault2/deps`, a few minutes the first time): DXVK native with its SDL3 window system, Wine's
`libs/vkd3d` (the HLSL compiler behind `D3DCompile`), and capstone 5.0.7 for the toolkit.

The install folder holds `MechAssault2` (the game), `lib/` (DXVK, found through the game's `$ORIGIN/lib`), `game_files`,
`pc_assets`, the licences and the defaults. Settings, saves and logs are in `~/.local/share/MechAssault2` (the game's
`%LOCALAPPDATA%\MechAssault2`). `--shortcuts start,desktop` adds a menu entry and a desktop launcher.

The toolkit writes the generated code in text mode, CRLF on Windows; on Linux the installer writes the same CRLF text
before the patch set is applied, so every file is checked against the same SHA-256 as on Windows.

The installer window is the Windows one: `python3 kit/installer/gui.py` (it needs Tk: `python3-tk`). Its Windows
polish (title bar colour, taskbar progress, dropping a file on it) falls back to plain, and the shipped fonts reach Tk
through a fontconfig file of its own.

The Scenario Editor is built with the game when the kit has its source (a checkout: `editor/CMakeLists.txt`; it also
fetches DirectXMath's headers) and installed as `MA2ScenarioEditor`, which the game's Editor button starts. Its Windows
code runs over the same platform layer: ImGui's Win32 backend on the SDL3 window layer, its file pickers on the
desktop's own dialog (SDL3: the portal, zenity or kdialog), Windows' fonts as the desktop's nearest faces
(fontconfig), and Linux paths for its `std::filesystem` code (`w32_posix_paths`). By hand:

```sh
cmake -S editor -B build-editor -G Ninja -DCMAKE_BUILD_TYPE=Release -DMA2_DXVK_DIR=<dxvk> -DMA2_WINE_DIR=<wine> \
      -DMA2_DXMATH_DIR=<DirectXMath>/Inc
ninja -C build-editor ma2_scenario_editor fmt_test
```

### Enhanced textures

HD (2x) and Ultra HD (4x) textures are made as on Windows with an AMD or Intel card: Real-ESRGAN through Vulkan, here
Real-ESRGAN's own Ubuntu build of `realesrgan-ncnn-vulkan` (the same release and model files as the Windows build;
`kit/installer/data/realesrgan-ncnn-vulkan-linux.json`, archive and files checked by SHA-256), in a Python environment
of the Enhancer's own with NumPy and Pillow (`python3-venv` on Debian and Ubuntu). Every graphics card goes this way on
Linux; PyTorch is not used.

Microsoft's `texconv.exe` and `texassemble.exe` are Windows programs, so `kit/enhancer/linux` is one program under both
names that makes the same DirectXTex calls for the options the packer passes, built once per user from DirectXTex,
DirectX-Headers, DirectXMath and bc7enc at pinned commits (it needs `libpng-dev`). Two choices differ from Windows and
neither changes the DDS format, size or mip count: PNGs are read with libpng the way WIC reads them (stored values,
straight alpha; DirectXTex's own Linux PNG loader gives linear, premultiplied colour), and BC7 is encoded by bc7enc
rather than DirectXTex's CPU codec, which is about 250 times slower (Windows uses the graphics card). Opaque blocks stay
exactly opaque. Every DDS passes the packer's own checks against its PNGs, as on Windows.

### Enhanced cutscenes

The 2x cutscene videos are made the way the Windows installer makes them on an AMD or Intel card: every distinct Bink
video stream through the same Real-ESRGAN Vulkan tool, frame by frame, blended with a Lanczos enlargement, then encoded
with libx264 into `game_files/Movie/Enhanced/2x` with each file's own audio. FFmpeg is the system's `ffmpeg` and
`ffprobe` (`sudo apt install ffmpeg`; it must decode Bink and have libx264, which Fedora's `ffmpeg-free` lacks: use RPM
Fusion's). The game opens the enhanced videos through the platform layer's path resolution, as every other file.

Not yet on native Linux: shaders built ahead of time, self-update, the report helper,
and the editor's live session with the game (named file mappings between processes): started from the game, the
editor opens beside it and the game carries on when it closes, as with the older protocol. `MA2_DXVK_DIR` and `MA2_WINE_DIR` use builds of your own;
`MA2_DEPS_DIR` moves the cache.

## Checking

`tools/linux_check.py` compiles every unit on Linux and compares the failures with `tools/linux_baseline.json`. It
needs DXVK's headers: `-DMA2_DXVK_INCLUDE=<dxvk>/include/native`.

## Status

- [x] The runtime and game layer compile (`linux_check.py`)
- [ ] The game links and runs from a disc (links with the generated code; first runs on hardware pending)
- [x] The installer builds the game natively (`install.py` on Linux, `linux_host.py`)
- [x] The installer's interface (`gui.py`)
- [x] The scenario editor builds and starts (first use on hardware pending)
- [x] The enhanced textures (Vulkan; first pack on hardware pending)
- [x] The enhanced cutscenes (Vulkan and the system's FFmpeg; first run on hardware pending)
