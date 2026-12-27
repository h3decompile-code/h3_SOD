@echo off
rem Builds both configurations without running the tests: x86 into build\Release (tools\build_release.cmd: the
rem engine, h3_game, h3_unit, h3_difftest, the stand and the oracle) and x64 into build\x64 (tools\build_x64.cmd: the
rem mod version's targets). Each runs in its own cmd so the vcvars32 and vcvars64 environments do not mix.
rem Exit code: 0 when both build, 1 when x86 fails, 2 when x64 fails (x64 still builds after an x86 failure: 3).
rem Then: tools\scripts\run_x64_checks.ps1 runs h3_unit and h3_control_smoke on x64.
setlocal
rem (not RC: CMake reads the RC environment variable as the resource compiler)
set BOTH_RC=0
echo === x86 (build\Release) ===
cmd /c ""%~dp0build_release.cmd""
if errorlevel 1 set /a BOTH_RC=BOTH_RC+1
echo === x64 (build\x64) ===
cmd /c ""%~dp0build_x64.cmd""
if errorlevel 1 set /a BOTH_RC=BOTH_RC+2
if not "%BOTH_RC%"=="0" echo build_both: failed (code %BOTH_RC%: 1 x86, 2 x64, 3 both)
exit /b %BOTH_RC%
