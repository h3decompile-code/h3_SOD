@echo off
rem Builds everything into build\Release (the engine, h3_game, h3_unit, h3_difftest) without running the tests.
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0.."
cmake -S . -B build\Release -G Ninja -DCMAKE_BUILD_TYPE=Release >nul || exit /b 1
cmake --build build\Release -j 4 2>&1
