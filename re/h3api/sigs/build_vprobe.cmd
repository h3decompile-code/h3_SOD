@echo off
rem Exact types of H3API virtual methods: compiles vprobe.cpp and dumps symbols to vprobe_symbols.txt.
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0"
cl /nologo /c /EHsc /std:c++17 /W0 /Fo:vprobe.obj vprobe.cpp > vprobe.log 2>&1
echo cl exit %ERRORLEVEL%
dumpbin /nologo /symbols vprobe.obj > vprobe_symbols.txt
