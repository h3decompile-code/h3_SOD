@echo off
rem Ghidra analyzeHeadless with the portable JDK from this folder.
set "TOOLS=%~dp0"
set "JAVA_HOME=%TOOLS%jdk-21.0.12.1+1"
set "PATH=%JAVA_HOME%\bin;%PATH%"
rem Keep Ghidra settings/cache inside the project instead of %APPDATA%/%LOCALAPPDATA%.
set "XDG_CONFIG_HOME=%TOOLS%ghidra-home\config"
set "XDG_CACHE_HOME=%TOOLS%ghidra-home\cache"
call "%TOOLS%ghidra_12.1.4_PUBLIC\support\analyzeHeadless.bat" %*
