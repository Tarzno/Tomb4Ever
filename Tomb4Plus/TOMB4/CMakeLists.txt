# Find dependencies

find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)
find_package(ZLIB REQUIRED)

# Use a proper bgfx CMake fork instead of original repository
include(FetchContent)

# Preprocessor definitions
add_compile_definitions(UNICODE)
add_compile_definitions(MA_AUDIO_SAMPLES)
add_compile_definitions(MA_AUDIO_ENGINE)
add_compile_definitions(LEVEL_EDITOR)
add_compile_definitions(FLYCHEAT_NOCLIP)
add_compile_definitions(TOMB4_EXPORTS)

# BGFX with proper CMake support
message(STATUS "Attempting to fetch bgfx...")
FetchContent_Declare(
  bgfx
  GIT_REPOSITORY https://github.com/bkaradzic/bgfx.cmake
  # Pinned: bgfx removed include/bgfx/platform.h on 2026-06-16 (bgfx#3761),
  # which this codebase still includes. This is the last tag before that.
  GIT_TAG v1.146.9299-547
)

# bx and bimg come with bgfx.cmake above, as its git submodules at the pinned tag
# (bx 64dcc73, bimg 0d3cfc2 for v1.146.9299-547). The two FetchContent_Declare
# of them at `master` that stood here were never made available - removed so no
# one reads them as the source of those libraries (THIRD_PARTY_NOTICES.md, log 994).


# Build bgfx tools including shaderc
set(BGFX_CONFIG_RENDERER_OPENGL ON CACHE BOOL "Enable OpenGL renderer")
set(BGFX_BUILD_TOOLS ON CACHE BOOL "Build BGFX tools" FORCE)
set(BGFX_BUILD_SHADERC ON CACHE BOOL "Build shaderc" FORCE)
set(BGFX_BUILD_EXAMPLES OFF CACHE BOOL "Disable examples" FORCE)

FetchContent_MakeAvailable(bgfx)

# After this, bgfx targets will be available but without namespace
# We need to create alias targets for proper namespacing
if(TARGET bgfx AND NOT TARGET bgfx::bgfx)
    add_library(bgfx::bgfx ALIAS bgfx)
    add_library(bx::bx ALIAS bx)
    add_library(bimg::bimg ALIAS bimg)
endif()

# SimpleINI
message(STATUS "Attempting to fetch simpleini...")
FetchContent_Declare(
  simpleini
  GIT_REPOSITORY https://github.com/brofield/simpleini.git
  # Pinned (log 994): tag v4.28. A release builds from the revisions that
  # THIRD_PARTY_NOTICES.md names; change both together.
  GIT_TAG 2b09bcb4fe08e8677b023f31bed1259ee076ee05
)
FetchContent_MakeAvailable(simpleini)

# MiniAudio
message(STATUS "Attempting to fetch miniaudio...")
FetchContent_Declare(
  miniaudio
  GIT_REPOSITORY https://github.com/mackron/miniaudio
  # Pinned (log 994): tag 0.11.26. See THIRD_PARTY_NOTICES.md.
  GIT_TAG 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6
)
FetchContent_MakeAvailable(miniaudio)

# Check if the miniaudio target is not already defined
if(NOT TARGET miniaudio)
  # If not, create the library and include stb_vorbis
  file(GLOB_RECURSE MINIAUDIO_SOURCES
      "${miniaudio_SOURCE_DIR}/extras/stb_vorbis.c"
  )
  add_library(miniaudio STATIC ${MINIAUDIO_SOURCES})
else()
  # If it exists, add stb_vorbis sources to the existing target if necessary
  # Note: Check if stb_vorbis is already included by the fetched miniaudio
  # If not, append it (assuming target allows modification)
  target_sources(miniaudio PRIVATE "${miniaudio_SOURCE_DIR}/extras/stb_vorbis.c")
endif()

# TinyJSON
message(STATUS "Attempting to fetch tinyjson...")
FetchContent_Declare(
  tinyjson
  GIT_REPOSITORY https://github.com/rafagafe/tiny-json
  # Pinned (log 994): commit 025cdde of 2021-06-18 (no tag). See THIRD_PARTY_NOTICES.md.
  GIT_TAG 025cdde5f2574290d8b2a8524bc257db2829bb7c
)
FetchContent_MakeAvailable(tinyjson)

add_library(tinyjson STATIC ${tinyjson_SOURCE_DIR}/tiny-json.c ${tinyjson_SOURCE_DIR}/tiny-json.h)

# Lua 5.4.8 as Plugin_ParticleSystem ships it (game/trng/particlesystem/lua,
# from the plugin's own repository at the revision of the installed game's
# DLL: 32-bit integers and float numbers, LUA_32BITS in its luaconf.h). Built
# as C; the plugin's script layer turns its C++ exceptions into lua_error()
# before they reach Lua, so longjmp is what unwinds. MIT licence.
file(GLOB T4P_LUA_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/game/trng/particlesystem/lua/*.c")
add_library(t4p_lua STATIC ${T4P_LUA_SOURCES})
if(NOT WIN32)
    target_compile_definitions(t4p_lua PRIVATE LUA_USE_POSIX)
endif()

# Gather source files
file(GLOB_RECURSE SRC_FILES
    "*.cpp"
    "*.h"
    "*.hpp"
)

if(APPLE)
    file(GLOB_RECURSE SRC_FILES_OBJCXX "*.mm")
    list(APPEND SRC_FILES ${SRC_FILES_OBJCXX})
    # The question window (log 1297) keeps many objects: reference counting by the compiler.
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/specific/ask_panel.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()

# Shader compilation setup
add_subdirectory(shaders)

# Create executable
add_executable(tomb4plus
	${SRC_FILES})

# The program file's name. The target keeps upstream's name, so their changes to this file still merge.
set_target_properties(tomb4plus PROPERTIES OUTPUT_NAME "tomb4ever-cli")
	
if(TARGET compile_shaders)
    add_dependencies(tomb4plus compile_shaders)
endif()

# Link with aliased targets
target_link_libraries(tomb4plus PRIVATE
    bgfx
    bx
    bimg
    SDL2::SDL2main
    SDL2::SDL2
    OpenGL::GL
    ZLIB::ZLIB
    miniaudio
    tinyjson
    t4p_lua
)

# Generic by-name system font lookup for TRNG WindowsFont= narration text
# (specific/trng_ttf_font.cpp) - resolves whatever font name a level's own
# script data names, via each OS's own font matching, rather than a
# hardcoded path.
if (APPLE)
    target_link_libraries(tomb4plus PRIVATE "-framework CoreText" "-framework CoreFoundation" "-framework Cocoa" "-framework CoreGraphics")
elseif (WIN32)
    target_link_libraries(tomb4plus PRIVATE Gdi32)
endif()

# Include directories
target_include_directories(tomb4plus PRIVATE
    ${SDL2_INCLUDE_DIRS}
    ${BGFX_INCLUDE_DIRS}
    ${bgfx_SOURCE_DIR}/bgfx/include
    ${bgfx_SOURCE_DIR}/bx/include
    ${bgfx_SOURCE_DIR}/bimg/include
    ${simpleini_SOURCE_DIR}
    ${miniaudio_SOURCE_DIR}
    ${tinyjson_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/specific/thirdparty
)

 if (MSVC)
	target_compile_definitions(tomb4plus PUBLIC UNICODE _UNICODE)
 else()
	# Falling off the end of a value-returning function is UB and has caused
	# real bugs here (see S_SoundPlaySampleLooped); make it a hard error.
	target_compile_options(tomb4plus PRIVATE -Werror=return-type)
 endif()