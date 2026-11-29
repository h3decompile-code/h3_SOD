@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
cl /nologo /c /EHsc /std:c++17 /d1reportAllClassLayout /Fo:layout.obj layout.cpp > layout.txt 2>&1
echo exit %ERRORLEVEL%
