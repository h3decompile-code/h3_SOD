@echo off
rem Builds the given x86 Release targets into build\Release without running the tests (-j 4).
rem   tools\build_targets.cmd h3_origplay h3_turnpass
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0.."
if not exist build\Release\build.ninja cmake -S . -B build\Release -G Ninja -DCMAKE_BUILD_TYPE=Release -DH3_ORACLE=OFF || exit /b 1
cmake --build build\Release -j 4 --target %* 2>&1
