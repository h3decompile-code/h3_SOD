@echo off
rem Builds the x64 configuration of the mod version into build\x64 (h3core, h3app, h3_game, h3_mcp, h3_unit) without
rem running the tests. The diff tests, the HD stand and the oracle are x86-only (tools\build_release.cmd).
rem   build_x64.cmd          - configure + build, stop at the first failing target
rem   build_x64.cmd keep     - configure + build, keep going past failures (collects every error)
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d "%~dp0.."
cmake -S . -B build\x64 -G Ninja -DCMAKE_BUILD_TYPE=Release >nul || exit /b 1
if /i "%1"=="keep" (
  cmake --build build\x64 -j 4 -- -k 0 2>&1
) else (
  cmake --build build\x64 -j 4 2>&1
)
