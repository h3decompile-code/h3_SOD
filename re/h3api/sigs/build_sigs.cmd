@echo off
rem Compiles H3API with probing call macros and dumps the instantiated signatures to sigs_symbols.txt.
rem Next: python -I tools\scripts\h3api_sigs.py sigs_symbols.txt single_header\H3API.hpp out.csv [rus_symbols.csv rus_out.csv]
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0"
cl /nologo /c /EHsc /std:c++17 /W3 /wd4005 /D_H3API_LIBRARY_ /Fo:sigs.obj sigs.cpp > sigs.log 2>&1
echo cl exit %ERRORLEVEL%
dumpbin /nologo /symbols sigs.obj > sigs_symbols.txt
echo dumpbin exit %ERRORLEVEL%
