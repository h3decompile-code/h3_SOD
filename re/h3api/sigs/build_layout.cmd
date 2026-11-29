@echo off
rem Class layouts of all H3API types (MSVC /d1reportAllClassLayout) -> layout_all.txt
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0"
cl /nologo /c /EHsc /std:c++17 /W0 /d1reportAllClassLayout /Fo:layout.obj ..\build\force_types.cpp > layout_all.txt 2>&1
echo cl exit %ERRORLEVEL%
