@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0"
cl /nologo /c /EHsc /std:c++17 /Zi /Fd:h3types_c.pdb /Fo:force_types.obj force_types.cpp > build_pdb.log 2>&1
echo cl exit %ERRORLEVEL%
link /nologo /DLL /NOENTRY /NODEFAULTLIB /FORCE:UNRESOLVED /DEBUG:FULL /PDB:h3types.pdb /OUT:h3types.dll force_types.obj >> build_pdb.log 2>&1
echo link exit %ERRORLEVEL%
