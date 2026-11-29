# A coverage pass of the diff tests under a watchdog: h3_difftest with H3_COVERAGE (tests/difftest/coverage.h).
# Usage: powershell -ExecutionPolicy Bypass -File tools\scripts\run_coverage.ps1 [-Filter "Diff_A|Diff_B"] [-Full]
#        [-Cov out.csv] [-Out log] [-Minutes 45] [-ExePath copy.exe]
# -ExePath runs a copy of h3_difftest.exe (the build can go on while a long pass runs).
# -Full sets H3_FULL=1 (allow -Minutes 90). Then: python -I tools/scripts/branch_coverage.py hits <out.csv>*; ... report
# (child processes of the harness, Diff_E2EMenu's cases, write <out.csv>.<pid>.csv).
param([string]$Filter = '', [switch]$Full, [string]$Cov = '', [string]$Out = '', [int]$Minutes = 45, [string]$ExePath = '')
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$env:H3_ORIGINAL_DIR = Join-Path $root 'Original'
if (-not (Test-Path $env:H3_ORIGINAL_DIR)) { $env:H3_ORIGINAL_DIR = (Join-Path (Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent) 'Original') }
$env:H3_GOG_EXE = Join-Path $root 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe'
if (-not (Test-Path $env:H3_GOG_EXE)) { $env:H3_GOG_EXE = (Join-Path (Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent) 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe') }
if (-not $Cov) { $Cov = Join-Path $root 'build\coverage\hits_run.csv' }
if (-not $Out) { $Out = Join-Path $root 'build\coverage\run.txt' }
$env:H3_COVERAGE = $Cov
Remove-Item Env:H3_COVERAGE_OWNER -ErrorAction SilentlyContinue
Remove-Item "$Cov*" -ErrorAction SilentlyContinue  # the run's file and its child processes' <Cov>.<pid>.csv
$env:H3_COVERAGE_BLOCKS = Join-Path $root 'build\coverage\gog_block_starts.txt'
# Each Diff_TownScreen case's number on stderr (an intermittent one-process crash there bypassed the crash filter:
# re/notes/oor-close-player.md).
$env:H3_TS_TRACE = '1'
if ($Full) { $env:H3_FULL = '1' } else { Remove-Item Env:H3_FULL -ErrorAction SilentlyContinue }
$exe = Join-Path $root 'build\Release\tests\h3_difftest.exe'
if ($ExePath) { $exe = (Resolve-Path $ExePath).Path }  # (PowerShell names ignore case: not $Exe)
$sp = @{ FilePath = $exe; WorkingDirectory = $root; RedirectStandardOutput = $Out;
         RedirectStandardError = "$Out.err"; PassThru = $true; WindowStyle = 'Hidden' }
if ($Filter) { $sp.ArgumentList = $Filter }
$p = Start-Process @sp
try { $p.PriorityClass = 'Idle' } catch {}  # the machine stays in use: tests only take idle CPU
$h = $p.Handle  # keeps the exit code readable after the process ends
if (-not $p.WaitForExit($Minutes * 60000)) {
    Stop-Process -Id $p.Id -Force
    'TIMEOUT (killed); last test:'
    Select-String -Path $Out -Pattern '^\[ RUN' | Select-Object -Last 1 | ForEach-Object { $_.Line }
}
# The harness restarts itself with the image's address range reserved: a leftover child of this exe (after a
# time-out or a crash of the parent) would keep the exe locked and run on.
# Children are found by their parent too: a copy of the exe run from elsewhere (buildullrun) has another path.
$all = @(Get-CimInstance Win32_Process -Filter "Name='h3_difftest.exe'")
$kill = @($all | Where-Object { $_.ExecutablePath -eq $exe -or $_.ParentProcessId -eq $p.Id } | ForEach-Object { $_.ProcessId })
$kill += @($all | Where-Object { $kill -contains $_.ParentProcessId } | ForEach-Object { $_.ProcessId })
$kill | Select-Object -Unique | ForEach-Object { Stop-Process -Id $_ -Force -ErrorAction SilentlyContinue }
"difftest exit $($p.ExitCode)"
Select-String -Path $Out -Pattern '^\[ FAIL|^[0-9]+ passed|^\[coverage\]' | ForEach-Object { $_.Line } | Select-Object -Last 12
