# PC test of the Ymir libretro core (ymir_core_test.cpp), built with the host compiler:
#
#   cmake -S cores/ymir/test -B build/ymir-test -G Ninja -DCMAKE_BUILD_TYPE=Release \
#       -DYMIR_SOURCE=/path/to/YmirPS5 -DLIBRETRO_INCLUDE=/path/to/folder/with/libretro.h
#   cmake --build build/ymir-test
#   build/ymir-test/ymir-core-test /path/to/bios/folder /path/to/game.chd
#
# YMIR_SOURCE is a Ymir (or YmirPS5) checkout with its submodules. Save states need cereal's headers, which YmirPS5's own
# build downloads: CEREAL_INCLUDE points at them (YmirPS5/build/ps5/_deps/ymir_ps5_cereal-src/include); without it the
# test runs with save states left out.
cmake_minimum_required(VERSION 3.28)
project(ymir-core-test LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(YMIR_SOURCE "" CACHE PATH "Ymir or YmirPS5 checkout")
set(LIBRETRO_INCLUDE "" CACHE PATH "Folder holding libretro.h")
set(CEREAL_INCLUDE "" CACHE PATH "cereal's include folder (save states)")
if (NOT EXISTS "${YMIR_SOURCE}/libs/ymir-core" OR NOT EXISTS "${LIBRETRO_INCLUDE}/libretro.h")
    message(FATAL_ERROR "set YMIR_SOURCE to a Ymir checkout and LIBRETRO_INCLUDE to the folder holding libretro.h")
endif ()

set(Ymir_ENABLE_IPO OFF CACHE BOOL "" FORCE)
add_subdirectory("${YMIR_SOURCE}" ymir EXCLUDE_FROM_ALL)

add_executable(ymir-core-test ymir_core_test.cpp ../ymir_libretro.cpp)
target_include_directories(ymir-core-test PRIVATE "${LIBRETRO_INCLUDE}")
target_link_libraries(ymir-core-test PRIVATE ymir::ymir-core)
if (CEREAL_INCLUDE)
    target_include_directories(ymir-core-test PRIVATE "${CEREAL_INCLUDE}" "${YMIR_SOURCE}/apps/ymir-sdl3/src")
else ()
    message(STATUS "Ymir core test: no CEREAL_INCLUDE, save states left out")
    target_compile_definitions(ymir-core-test PRIVATE YMIR_LIBRETRO_NO_STATES)
endif ()
