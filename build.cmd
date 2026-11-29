@echo off
rem Build (x86, Ninja, MSVC 2019) and run tests.
rem   build.cmd            - configure + build Release + run tests
rem   build.cmd Debug      - same for Debug
rem   build.cmd nobuild    - only run tests of an existing Release build
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=Release
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0"
set BLD=build\%CFG%
if /i "%CFG%"=="nobuild" (
  set BLD=build\Release
  goto test
)
cmake -S . -B %BLD% -G Ninja -DCMAKE_BUILD_TYPE=%CFG% || exit /b 1
cmake --build %BLD% || exit /b 1
:test
ctest --test-dir %BLD% --output-on-failure
