# YmirStation - ymir-core and its libretro adapter (ymir_libretro.cpp) for the PS5, configured by tools/build-ymir.sh.
# The adapter is a target of this project so it compiles with exactly ymir-core's definitions and include folders.
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.28)
project(ymir-libretro LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# No C++20 module scanning, as Ymir's own CMakeLists.txt has it for the PS5: clang-scan-deps calls the compiler without
# the PS5 target the wrapper adds (tooling/prospero-clang18), and then rejects the precompiled header made for it.
# Ymir's setting covers only its own folder; this one covers the adapter.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(YMIR_SOURCE "" CACHE PATH "Ymir checkout (mainline, patched by tools/build-ymir.sh, or YmirPS5), with its submodules")
set(LIBRETRO_INCLUDE "" CACHE PATH "Folder holding libretro.h")
set(CEREAL_INCLUDE "" CACHE PATH "cereal's include folder")
foreach (_need IN ITEMS "${YMIR_SOURCE}/libs/ymir-core" "${LIBRETRO_INCLUDE}/libretro.h"
                        "${CEREAL_INCLUDE}/cereal/cereal.hpp")
    if (NOT EXISTS "${_need}")
        message(FATAL_ERROR "missing ${_need} (see tools/build-ymir.sh)")
    endif ()
endforeach ()

# Ymir as a subproject builds its core alone (Ymir_LIBRARY_ONLY), with its vendored libraries.
add_subdirectory("${YMIR_SOURCE}" ymir)

add_library(ymir_libretro STATIC ymir_libretro.cpp)
target_include_directories(ymir_libretro PRIVATE "${LIBRETRO_INCLUDE}" "${CEREAL_INCLUDE}"
                                                 "${YMIR_SOURCE}/apps/ymir-sdl3/src")
target_link_libraries(ymir_libretro PRIVATE ymir::ymir-core)
