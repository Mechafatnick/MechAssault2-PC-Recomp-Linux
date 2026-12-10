cmake_minimum_required(VERSION 3.20)
project(platform C)

# Platform layer
#   xbox_winnt.h   - Win32 / NT type vocabulary (header only)
#   win32_compat.* - POSIX implementation of generic Win32 host primitives
#
# On Windows the real <windows.h> is used, so this is an INTERFACE library
# that only contributes the src/ include path. On Linux it is a real static
# library carrying the POSIX primitive implementations.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# src/, the directory this one lives in. Resolved relative to here rather than
# via CMAKE_SOURCE_DIR, which points at the *consuming* project's root when a
# game project pulls xboxrecomp in with add_subdirectory() -- the documented
# integration pattern -- and would send "platform/xbox_winnt.h" looking in the
# game's own src/ tree. PROJECT_SOURCE_DIR is no good either: this file
# declares its own project().
get_filename_component(XBOXRECOMP_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

if(WIN32)
    add_library(platform STATIC pc_frontend.c)
    target_include_directories(platform PUBLIC ${XBOXRECOMP_SRC_DIR})
elseif(MA2_LINUX)
    # The Windows code's platform on Linux (linux/linux.cmake): the toolkit's POSIX primitives and this port's
    # files, system, window and input, audio and exception layers.
    add_library(platform STATIC win32_compat.c pc_frontend.c
        linux/win32_host.c linux/win32_host_sys.c linux/win32_host_window.c linux/win32_host_seh.c
        linux/win32_host_audio.c)
    target_include_directories(platform PUBLIC ${XBOXRECOMP_SRC_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(platform PUBLIC ma2_win32_linux)
    target_link_libraries(ma2_d3dcompiler PUBLIC platform)
    # main() calling wWinMain, for the Windows programs built here (the Scenario Editor).
    add_library(ma2_wwinmain STATIC linux/wwinmain.c)
    target_link_libraries(ma2_wwinmain PUBLIC platform)
    add_library(ma2_wmain STATIC linux/wmain.c)
    target_link_libraries(ma2_wmain PUBLIC platform)
else()
    add_library(platform STATIC win32_compat.c pc_frontend.c)
    target_include_directories(platform PUBLIC
        ${XBOXRECOMP_SRC_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    find_package(Threads REQUIRED)
    target_link_libraries(platform PUBLIC Threads::Threads)
    target_compile_options(platform PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
endif()
