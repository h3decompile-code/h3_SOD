@echo off
rem Supplementary PDB with complete definitions of types that h3types.pdb has only as forward declarations.
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d "%~dp0"
cl /nologo /c /EHsc /std:c++17 /Zi /Fd:h3complete_c.pdb /Fo:force_complete.obj force_complete.cpp > build_complete.log 2>&1
echo cl exit %ERRORLEVEL%
link /nologo /DLL /NOENTRY /NODEFAULTLIB /FORCE:UNRESOLVED /DEBUG:FULL /PDB:h3complete.pdb /OUT:h3complete.dll force_complete.obj >> build_complete.log 2>&1
echo link exit %ERRORLEVEL%
