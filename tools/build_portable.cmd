@echo off
rem Builds h3_game.exe to give away: no path of this machine inside, the game is found next to the exe.
rem Output: build\Portable\src\h3_game.exe (the MSVC runtime is linked in) and, for the mod version, its texts in
rem build\Portable\src\H3SOD_Data\lang (our own files' folder, src\app\data_folder.h).
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0.."
cmake -S . -B build\Portable -G Ninja -DCMAKE_BUILD_TYPE=Release -DH3_GAME_PORTABLE=ON >nul || exit /b 1
cmake --build build\Portable --target h3_game 2>&1
