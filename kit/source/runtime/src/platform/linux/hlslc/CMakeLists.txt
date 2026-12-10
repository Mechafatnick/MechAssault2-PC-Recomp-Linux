# d3dcompiler on Linux: vkd3d-shader (Wine's HLSL compiler) built as a static library, and D3DCompile, D3DReflect
# and the blob functions on top of it (d3dcompile.c). Only the HLSL -> DXBC path is used.
#
#   MA2_WINE_DIR   a Wine checkout with libs/vkd3d and include/wine (a sparse checkout of those two is enough)
#   MA2_DXVK_INCLUDE  DXVK's Win32/DirectX headers (set by ../linux.cmake)
set(MA2_WINE_DIR "" CACHE PATH "Wine checkout (libs/vkd3d and include/wine): the HLSL compiler")
set(V ${MA2_WINE_DIR}/libs/vkd3d)
if(NOT EXISTS ${V}/libs/vkd3d-shader/hlsl.y)
    message(FATAL_ERROR "MA2_WINE_DIR has no libs/vkd3d: '${MA2_WINE_DIR}' (git sparse-checkout of wine-mirror/wine: libs/vkd3d include/wine)")
endif()
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)
set(G ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${G}/wine)
# Wine's list/rbtree only, not all of include/wine: its other headers clash.
configure_file(${MA2_WINE_DIR}/include/wine/rbtree.h ${G}/wine/rbtree.h COPYONLY)
configure_file(${MA2_WINE_DIR}/include/wine/list.h ${G}/wine/list.h COPYONLY)
foreach(n hlsl preproc)
    add_custom_command(OUTPUT ${G}/${n}.tab.c ${G}/${n}.tab.h
        COMMAND ${BISON_EXECUTABLE} -d -o ${G}/${n}.tab.c ${V}/libs/vkd3d-shader/${n}.y
        DEPENDS ${V}/libs/vkd3d-shader/${n}.y VERBATIM)
    add_custom_command(OUTPUT ${G}/${n}.yy.c
        COMMAND ${FLEX_EXECUTABLE} -o ${G}/${n}.yy.c ${V}/libs/vkd3d-shader/${n}.l
        DEPENDS ${V}/libs/vkd3d-shader/${n}.l VERBATIM)
endforeach()
file(GLOB MA2_VKD3D_SHADER_SOURCES ${V}/libs/vkd3d-shader/*.c)
add_library(ma2_vkd3d_shader STATIC ${MA2_VKD3D_SHADER_SOURCES}
    ${V}/libs/vkd3d-common/debug.c
    ${V}/libs/vkd3d-common/memory.c ${V}/libs/vkd3d-common/string.c
    ${G}/hlsl.tab.c ${G}/hlsl.tab.h ${G}/hlsl.yy.c
    ${G}/preproc.tab.c ${G}/preproc.tab.h ${G}/preproc.yy.c)
target_include_directories(ma2_vkd3d_shader BEFORE
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/shim ${CMAKE_CURRENT_SOURCE_DIR} ${G} ${V}/include/private ${V}/libs/vkd3d-shader
            ${MA2_DXVK_INCLUDE}
    PUBLIC ${V}/include)
target_compile_definitions(ma2_vkd3d_shader PRIVATE _GNU_SOURCE LIBVKD3D_SHADER_SOURCE VKD3D_NO_WIN32_TYPES)
target_compile_options(ma2_vkd3d_shader PRIVATE -O2 -w -fvisibility=hidden "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/config.h\"")
find_package(Threads REQUIRED)
target_link_libraries(ma2_vkd3d_shader PUBLIC Threads::Threads m ${CMAKE_DL_LIBS})

add_library(ma2_d3dcompiler STATIC d3dcompile.c)
target_include_directories(ma2_d3dcompiler PRIVATE ${MA2_DXVK_INCLUDE})
target_compile_definitions(ma2_d3dcompiler PRIVATE COBJMACROS)
target_compile_options(ma2_d3dcompiler PRIVATE -O2)
target_link_libraries(ma2_d3dcompiler PUBLIC ma2_vkd3d_shader)

add_executable(ma2_hlsltest EXCLUDE_FROM_ALL hlsltest.c)
target_include_directories(ma2_hlsltest PRIVATE ${MA2_DXVK_INCLUDE})
target_compile_definitions(ma2_hlsltest PRIVATE COBJMACROS)
target_link_libraries(ma2_hlsltest PRIVATE ma2_d3dcompiler)
