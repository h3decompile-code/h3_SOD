# Heroes of Might and Magic III (SoD 3.2, RUS) — a reimplementation.
# Build: build.cmd (MSVC x86 + Ninja from VS 2019). Structure layouts match the original only on x86-32.
# tools/build_x64.cmd configures the x64 build of the mod version (docs/architecture-plan.md section 7): the engine, the
# game, h3_mcp and h3_unit; the diff tests, the HD stand and the oracle load the 32-bit exe and stay x86-only
# (re/notes/x64-blockers.md).
cmake_minimum_required(VERSION 3.16)
project(Heroes3AI LANGUAGES CXX)

if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(H3_X86 ON)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(H3_X86 OFF)
    message(STATUS "x64 build: the diff tests, the HD stand and the oracle are not built (x86-only)")
else()
    message(FATAL_ERROR "An x86 (vcvars32) or x64 (vcvars64) toolchain is required")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# compile_commands.json for clang-tidy (docs/coding-style.md).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Static CRT: the tests and the stand do not depend on installed redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    add_compile_options(/W4 /utf-8 /permissive- /Zc:__cplusplus)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Installed game folder (read-only) for tests on real resources: the H3_ORIGINAL_DIR environment variable,
# otherwise Original next to the sources. The tests also read it at run time (the environment variable wins); without
# game data they are skipped (SKIP).
if(DEFINED ENV{H3_ORIGINAL_DIR})
    set(H3_ORIGINAL_DIR_DEFAULT "$ENV{H3_ORIGINAL_DIR}")
else()
    set(H3_ORIGINAL_DIR_DEFAULT "${CMAKE_SOURCE_DIR}/Original")
endif()
set(H3_ORIGINAL_DIR "${H3_ORIGINAL_DIR_DEFAULT}" CACHE PATH "Installed game (read-only)")

add_subdirectory(src)

enable_testing()
add_subdirectory(tests)
