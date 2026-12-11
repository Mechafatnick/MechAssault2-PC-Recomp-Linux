# texconv / texassemble for the Enhancer on Linux (see ma2texconv.cpp).
# Built by the installer (installer/linux_host.py) against DirectXTex, DirectX-Headers and DirectXMath
# fetched at the commits pinned in installer/data/linux-deps.json and installed into one prefix
# (pass it as CMAKE_PREFIX_PATH).
cmake_minimum_required(VERSION 3.20)
project(ma2texconv LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(directxtex CONFIG REQUIRED)
find_package(PNG REQUIRED)              # PNGs are read with libpng directly, as WIC gives them (see ma2texconv.cpp)

add_executable(texconv ma2texconv.cpp)
target_link_libraries(texconv PRIVATE Microsoft::DirectXTex PNG::PNG)

# bc7enc (bc7enc_rdo's bc7enc.cpp, MIT): a fast CPU BC7 encoder, used in place of DirectXTex's own.
set(MA2_BC7ENC_DIR "" CACHE PATH "Folder holding bc7enc.cpp and bc7enc.h")
if(MA2_BC7ENC_DIR)
  target_sources(texconv PRIVATE "${MA2_BC7ENC_DIR}/bc7enc.cpp" "${MA2_BC7ENC_DIR}/bc7decomp.cpp")
  target_include_directories(texconv PRIVATE "${MA2_BC7ENC_DIR}")
  target_compile_definitions(texconv PRIVATE MA2_HAVE_BC7ENC)
  find_package(OpenMP REQUIRED)
  target_link_libraries(texconv PRIVATE OpenMP::OpenMP_CXX)
endif()

# The same program under its second name (it picks the tool by the name it was started under).
add_custom_command(TARGET texconv POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:texconv> $<TARGET_FILE_DIR:texconv>/texassemble)
