# The Linux build of the Windows code (docs/linux-native.md). Included by runtime/CMakeLists.txt when the target is not
# Windows; sets MA2_LINUX, which the runtime's and the game's CMakeLists test where they choose their Windows sources.
#
# What it needs (tools/linux/build.sh fetches and builds the last two):
#   SDL3                     find_package(SDL3) (CMAKE_PREFIX_PATH for one of your own)
#   FFmpeg                   pkg-config libavcodec libavformat libavutil libswscale libswresample
#   DXVK native, SDL3 WSI    MA2_DXVK_DIR: its install prefix (include/dxvk, lib*/libdxvk_d3d11.so, pkgconfig)
#   vkd3d-shader sources     MA2_WINE_DIR: a Wine checkout with libs/vkd3d and include/wine (hlslc/)
#
# Every unit that includes the Windows headers compiles with the platform layer's stand-ins first (linux/include),
# msvc_compat.h ahead of its first line, and DXVK's Win32/DirectX headers after them: the interface target
# ma2_win32_linux, which the platform library passes on to everything that links it. The Windows import libraries
# the CMakeLists name (d3d11, dxgi, d3dcompiler, xinput, winmm, ...) are interface targets of the same names here:
# DXVK for Direct3D and DXGI, hlslc for the compiler, and nothing for the rest, whose functions the platform library
# has. So the Windows link lines stand as they are.
set(MA2_LINUX ON)
set(MA2_LINUX_DIR ${CMAKE_CURRENT_LIST_DIR})
option(MA2_LINUX_WARNINGS "Show GCC's/Clang's warnings for the Windows sources" OFF)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
find_package(SDL3 REQUIRED CONFIG)

set(MA2_DXVK_DIR "" CACHE PATH "DXVK native's install prefix (include/dxvk and its libraries)")
if(MA2_DXVK_DIR)
    set(ENV{PKG_CONFIG_PATH} "${MA2_DXVK_DIR}/lib/pkgconfig:${MA2_DXVK_DIR}/lib/x86_64-linux-gnu/pkgconfig:${MA2_DXVK_DIR}/lib64/pkgconfig:$ENV{PKG_CONFIG_PATH}")
endif()
pkg_check_modules(MA2_DXVK_D3D11 REQUIRED IMPORTED_TARGET GLOBAL dxvk-d3d11)
pkg_check_modules(MA2_DXVK_DXGI REQUIRED IMPORTED_TARGET GLOBAL dxvk-dxgi)
list(GET MA2_DXVK_D3D11_INCLUDE_DIRS 0 MA2_DXVK_INCLUDE)
set(MA2_DXVK_INCLUDE ${MA2_DXVK_INCLUDE} CACHE INTERNAL "")
pkg_check_modules(MA2_FFMPEG REQUIRED IMPORTED_TARGET GLOBAL libavcodec libavformat libavutil libswscale libswresample)

add_library(ma2_win32_linux INTERFACE)
target_compile_options(ma2_win32_linux INTERFACE
    "SHELL:-include \"${MA2_LINUX_DIR}/msvc_compat.h\""    # (quoted: an install folder may have spaces)
    # MSVC merges C tentative definitions across units (generated chunks share some); GCC and Clang need -fcommon.
    $<$<COMPILE_LANGUAGE:C>:-fcommon>
    # The generated code reads guest memory through casts of every width, as MSVC allows.
    -fno-strict-aliasing
    # MSVC's warnings are not GCC's: the Windows code is checked by its own build (MA2_LINUX_WARNINGS=ON shows them).
    $<$<NOT:$<BOOL:${MA2_LINUX_WARNINGS}>>:-w>)
# MSVC takes an undeclared function, an int for a pointer and mismatched pointer types with a warning (C4013, C4047,
# C4133); GCC 14+ and Clang 16+ make them errors. The game's C, generated and written, is MSVC's dialect.
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
    target_compile_options(ma2_win32_linux INTERFACE $<$<COMPILE_LANGUAGE:C>:-fpermissive>)
elseif(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_compile_options(ma2_win32_linux INTERFACE $<$<COMPILE_LANGUAGE:C>:-Wno-error=implicit-function-declaration
        -Wno-error=int-conversion -Wno-error=incompatible-pointer-types -Wno-error=incompatible-function-pointer-types>)
endif()
target_include_directories(ma2_win32_linux BEFORE INTERFACE ${MA2_LINUX_DIR}/include)
target_include_directories(ma2_win32_linux INTERFACE ${MA2_DXVK_INCLUDE})
target_link_libraries(ma2_win32_linux INTERFACE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS} m)

add_subdirectory(${MA2_LINUX_DIR}/hlslc ${CMAKE_BINARY_DIR}/ma2_hlslc)

# The Windows import libraries, by name.
foreach(lib d3d11 dxgi d3dcompiler dxguid kernel32 user32 gdi32 bcrypt xinput winmm ole32 avrt xaudio2_8
            mfplat mfreadwrite mfuuid mf dbghelp shell32 shlwapi advapi32 winhttp dwmapi psapi)
    if(NOT TARGET ${lib})
        add_library(${lib} INTERFACE)
    endif()
endforeach()
target_link_libraries(d3d11 INTERFACE PkgConfig::MA2_DXVK_D3D11)
target_link_libraries(dxgi INTERFACE PkgConfig::MA2_DXVK_DXGI)
target_link_libraries(d3dcompiler INTERFACE ma2_d3dcompiler)
