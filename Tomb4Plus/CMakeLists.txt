cmake_minimum_required(VERSION 3.20)

# The oldest macOS the engine runs on - without this, the one it is built on. The app (manager/) needs the same.
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "The oldest macOS the engine runs on" FORCE)
endif()

if(APPLE)
    project(Tomb4Plus LANGUAGES C CXX OBJCXX)
else()
    project(Tomb4Plus LANGUAGES C CXX)
endif()

# bx (bgfx) requires C++20 as of 2025; the game code builds fine with it too.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# File names in the program (asserts of the libraries) start here, not at the root of the disk of whoever built it.
if(NOT MSVC)
    add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=")
endif()

add_subdirectory(TOMB4)
