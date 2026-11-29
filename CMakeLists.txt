# Heroes of Might and Magic III (SoD 3.2, RUS) — a reimplementation.
# Build: build.cmd (MSVC x86 + Ninja from VS 2019). Structure layouts match the original only on x86-32.
cmake_minimum_required(VERSION 3.16)
project(Heroes3AI LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "A 32-bit toolchain is required (vcvars32): structure layouts and the diff-test stand assume x86")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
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
