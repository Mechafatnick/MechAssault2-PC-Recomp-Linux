# The Scenario Editor on Linux (docs/linux-native.md). On Windows the editor is built with build.cmd; this file builds
# the same sources on Linux over the game's platform layer (kit/source/runtime/src/platform/linux): the Win32 window and
# its messages on SDL3, Direct3D 11 on DXVK native, D3DCompile on vkd3d-shader. build.cmd's flags, in GCC's words.
#
#   cmake -S editor -B build-editor -G Ninja -DCMAKE_BUILD_TYPE=Release -DMA2_DXVK_DIR=<dxvk> -DMA2_WINE_DIR=<wine>
#   ninja -C build-editor ma2_scenario_editor fmt_test
cmake_minimum_required(VERSION 3.20)
project(ma2_scenario_editor C CXX)
if(WIN32)
    message(FATAL_ERROR "On Windows the Scenario Editor is built with editor/build.cmd")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(MA2_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../kit/source" ABSOLUTE)
include(${MA2_SOURCE}/runtime/src/platform/linux/linux.cmake)
add_subdirectory(${MA2_SOURCE}/runtime/src/platform ${CMAKE_BINARY_DIR}/platform)

set(IMGUI ${MA2_SOURCE}/game/vendor/imgui-1.92.5)
# DirectXMath (header only, MIT): the folder holding DirectXMath.h (its Inc/); the installer fetches it (linux-deps.json).
set(MA2_DXMATH_DIR "" CACHE PATH "DirectXMath's Inc folder")
if(NOT EXISTS "${MA2_DXMATH_DIR}/DirectXMath.h")
    message(FATAL_ERROR "MA2_DXMATH_DIR has no DirectXMath.h: '${MA2_DXMATH_DIR}' (github.com/microsoft/DirectXMath, Inc/)")
endif()
set(MODELS ${CMAKE_CURRENT_SOURCE_DIR}/models)
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE MA2SE_GIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(DEFINED ENV{MA2SE_GIT_ID})
    set(MA2SE_GIT $ENV{MA2SE_GIT_ID})
elseif(NOT MA2SE_GIT)
    set(MA2SE_GIT dev)
endif()

# build.cmd's CFLAGS: /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /DIMGUI_ENABLE_TEST_ENGINE /DNDEBUG
add_library(ma2se_flags INTERFACE)
target_compile_definitions(ma2se_flags INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS IMGUI_ENABLE_TEST_ENGINE NDEBUG
                           MA2SE_GIT="${MA2SE_GIT}")
target_link_libraries(ma2se_flags INTERFACE platform)

file(GLOB MA2SE_CORE CONFIGURE_DEPENDS src/core/*.cpp)
add_library(ma2core STATIC ${MA2SE_CORE})
target_include_directories(ma2core PUBLIC ${MODELS})
target_link_libraries(ma2core PUBLIC ma2se_flags)

file(GLOB MA2SE_MODELS CONFIGURE_DEPENDS models/src/*.cpp)
add_library(ma2models STATIC ${MA2SE_MODELS})
target_include_directories(ma2models PUBLIC ${MODELS})
target_link_libraries(ma2models PUBLIC ma2se_flags)

add_library(ma2se_imgui STATIC ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
            ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp ${IMGUI}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(ma2se_imgui PUBLIC ${IMGUI} ${IMGUI}/backends ${IMGUI}/misc/cpp)
target_link_libraries(ma2se_imgui PUBLIC ma2se_flags)

add_executable(fmt_test tests/fmt_test.cpp)
target_link_libraries(fmt_test PRIVATE ma2core ma2models ma2_wmain)

# res/editor.rc's RCDATA (201 the dictionary, 202 the palette verdicts), built in with .incbin: FindResource finds them
# in w32_resources (platform/linux/win32_host_sys.c). The icon is the desktop file's; the manifest and version are Windows'.
set(MA2SE_RESOURCES 201 ${CMAKE_CURRENT_SOURCE_DIR}/data/catalog.json 202 ${CMAKE_CURRENT_SOURCE_DIR}/data/palette_kinds.tsv)
set(res_c "/* made by editor/CMakeLists.txt from res/editor.rc's RCDATA */\n#include <windows.h>\n")
set(res_table "")
set(res_files "")
list(LENGTH MA2SE_RESOURCES n)
math(EXPR last "${n} - 1")
foreach(i RANGE 0 ${last} 2)
    math(EXPR j "${i} + 1")
    list(GET MA2SE_RESOURCES ${i} id)
    list(GET MA2SE_RESOURCES ${j} file)
    list(APPEND res_files ${file})
    string(APPEND res_c "__asm__(\".section .rodata\\n.balign 16\\nma2se_res_${id}:\\n.incbin \\\"${file}\\\"\\nma2se_res_${id}_end:\\n.byte 0\\n.previous\");\n")
    string(APPEND res_c "extern const unsigned char ma2se_res_${id}[] __asm__(\"ma2se_res_${id}\"), ma2se_res_${id}_end[] __asm__(\"ma2se_res_${id}_end\");\n")
    string(APPEND res_table "    { ${id}, 10, ma2se_res_${id}, ma2se_res_${id}_end },\n")
endforeach()
string(APPEND res_c "const W32Resource w32_resources[] = {\n${res_table}    { 0, 0, 0, 0 }\n};\n")
# The editor works with std::filesystem, which takes Linux paths: the platform hands paths back in that form (win32_host.c).
string(APPEND res_c "const int w32_posix_paths = 1;\n")
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/ma2se_resources.c CONTENT "${res_c}")
set_source_files_properties(${CMAKE_BINARY_DIR}/ma2se_resources.c PROPERTIES OBJECT_DEPENDS "${res_files}")

file(GLOB MA2SE_APP CONFIGURE_DEPENDS src/app/*.cpp)
add_library(ma2se_resources OBJECT ${CMAKE_BINARY_DIR}/ma2se_resources.c)    # (an object: nothing else names its table)
target_link_libraries(ma2se_resources PRIVATE platform)
add_executable(ma2_scenario_editor ${MA2SE_APP} $<TARGET_OBJECTS:ma2se_resources>)
target_include_directories(ma2_scenario_editor PRIVATE src/app ${MA2_DXMATH_DIR})
target_compile_options(ma2_scenario_editor PRIVATE "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/app/tooltip_wrap.h\"")
target_link_libraries(ma2_scenario_editor PRIVATE ma2core ma2models ma2se_imgui ma2_wwinmain d3d11 dxgi d3dcompiler)
# DXVK beside the game: the editor sits in the install folder too, so lib/ is the same folder.
set_target_properties(ma2_scenario_editor PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/lib"
                      OUTPUT_NAME "MA2ScenarioEditor")
# DT_RPATH, not DT_RUNPATH: it also finds libdxvk_dxgi for libdxvk_d3d11, which has no search path of its own.
target_link_options(ma2_scenario_editor PRIVATE -Wl,--disable-new-dtags)
