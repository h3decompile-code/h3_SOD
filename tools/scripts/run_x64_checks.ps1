# The x64 routine check after a block: h3_unit, h3_control_smoke and h3_mods_menu_smoke from build\x64
# (tools\build_x64.cmd or tools\build_both.cmd first). The diff tests, the HD stand and the oracle are x86-only
# (run_suite.ps1).
# Usage: powershell -ExecutionPolicy Bypass -File tools\scripts\run_x64_checks.ps1 [-Minutes 15]
# Each test runs at Idle priority with H3_AV_MUTE=1 under a watchdog (on time-out only its own PID tree is killed).
# Prints each test's last lines and exit code; the script's exit code is 0 when both pass (77 = skipped counts as
# a pass only for the smoke test, which skips without game data).
param([int]$Minutes = 15)
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$env:H3_ORIGINAL_DIR = Join-Path $root 'Original'
$env:H3_GOG_EXE = Join-Path $root 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe'
# A worktree has no git-ignored game data: fall back to the main checkout's.
$common = Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent
if (-not (Test-Path $env:H3_ORIGINAL_DIR)) { $env:H3_ORIGINAL_DIR = Join-Path $common 'Original' }
if (-not (Test-Path $env:H3_GOG_EXE)) { $env:H3_GOG_EXE = Join-Path $common 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe' }
$env:H3_AV_MUTE = '1'
$bin = Join-Path $root 'build\x64'
$out = Join-Path $env:TEMP 'h3_x64_checks'
New-Item -ItemType Directory -Force $out | Out-Null

function Invoke-Checked([string]$name, [string]$exe, [string[]]$arguments) {
    if (-not (Test-Path $exe)) { "$name : MISSING $exe (build x64 first)"; return 1 }
    $log = Join-Path $out "$name.txt"
    $sp = @{ FilePath = $exe; WorkingDirectory = $root; RedirectStandardOutput = $log;
             RedirectStandardError = "$log.err"; PassThru = $true; WindowStyle = 'Hidden' }
    # Start-Process does not quote the arguments (the checkout's path has a space).
    if ($arguments) { $sp.ArgumentList = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' ' }
    $p = Start-Process @sp
    try { $p.PriorityClass = 'Idle' } catch {}
    $h = $p.Handle  # keeps the exit code readable after the process ends
    if (-not $p.WaitForExit($Minutes * 60000)) {
        & taskkill /T /F /PID $p.Id | Out-Null
        "$name : TIMEOUT (killed PID $($p.Id))"
        return 1
    }
    Get-Content $log -Tail 3
    "$name : exit $($p.ExitCode) (log $log)"
    return $p.ExitCode
}

$rc = 0
$u = Invoke-Checked 'h3_unit' (Join-Path $bin 'tests\h3_unit.exe') @()
$u | Select-Object -SkipLast 1
if ($u[-1] -ne 0) { $rc = 1 }
$s = Invoke-Checked 'h3_control_smoke' (Join-Path $bin 'tests\h3_control_smoke.exe') @(
    (Join-Path $bin 'src\h3_game.exe'), (Join-Path $bin 'src\h3_mcp.exe'))
$s | Select-Object -SkipLast 1
if ($s[-1] -ne 0 -and $s[-1] -ne 77) { $rc = 1 }
$v = Invoke-Checked 'h3_mods_menu_smoke' (Join-Path $bin 'tests\h3_mods_menu_smoke.exe') @(
    (Join-Path $bin 'src\h3_game.exe'))
$v | Select-Object -SkipLast 1
if ($v[-1] -ne 0 -and $v[-1] -ne 77) { $rc = 1 }
"x64 checks: $(if ($rc) { 'FAILED' } else { 'passed' })"
exit $rc
