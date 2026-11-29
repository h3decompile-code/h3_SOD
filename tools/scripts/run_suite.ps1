# The sampled diff suite (or a filter) plus h3_unit under a watchdog; the check after every merge.
# Usage: powershell -ExecutionPolicy Bypass -File tools\scripts\run_suite.ps1 [-Filter "Diff_A|Diff_B"] [-Out path] [-Minutes 45]
# Run it in the background; it prints the failures, the summary line, the exit code and h3_unit's summary.
param([string]$Filter = '', [string]$Out = '', [int]$Minutes = 45)
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$env:H3_ORIGINAL_DIR = Join-Path $root 'Original'
$env:H3_GOG_EXE = Join-Path $root 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe'
# A worktree has no git-ignored game data: fall back to the main checkout's.
if (-not (Test-Path $env:H3_ORIGINAL_DIR)) { $env:H3_ORIGINAL_DIR = (Join-Path (Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent) 'Original') }
if (-not (Test-Path $env:H3_GOG_EXE)) { $env:H3_GOG_EXE = (Join-Path (Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent) 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe') }
if (-not $Out) { $Out = Join-Path $env:TEMP 'h3_suite.txt' }
$exe = Join-Path $root 'build\Release\tests\h3_difftest.exe'
$sp = @{ FilePath = $exe; WorkingDirectory = $root; RedirectStandardOutput = $Out;
           RedirectStandardError = "$Out.err"; PassThru = $true; WindowStyle = 'Hidden' }
if ($Filter) { $sp.ArgumentList = $Filter }
$p = Start-Process @sp
try { $p.PriorityClass = 'Idle' } catch {}  # the machine stays in use: tests only take idle CPU
$h = $p.Handle  # keeps the exit code readable after the process ends
if (-not $p.WaitForExit($Minutes * 60000)) { Stop-Process -Id $p.Id -Force; 'TIMEOUT (killed)' }
# The harness restarts itself with the image's address range reserved: a leftover child of this exe (after a
# time-out or a crash of the parent) would keep the exe locked and run on.
# Children are found by their parent too: a copy of the exe run from elsewhere (buildullrun) has another path.
$all = @(Get-CimInstance Win32_Process -Filter "Name='h3_difftest.exe'")
$kill = @($all | Where-Object { $_.ExecutablePath -eq $exe -or $_.ParentProcessId -eq $p.Id } | ForEach-Object { $_.ProcessId })
$kill += @($all | Where-Object { $kill -contains $_.ParentProcessId } | ForEach-Object { $_.ProcessId })
$kill | Select-Object -Unique | ForEach-Object { Stop-Process -Id $_ -Force -ErrorAction SilentlyContinue }
"difftest exit $($p.ExitCode) (-1073741819 = access violation: see $Out.err, rerun with H3_LOG_EXCEPTIONS=1)"
Select-String -Path $Out -Pattern '^\[ FAIL|^[0-9]+ passed' | ForEach-Object { $_.Line } | Select-Object -Last 6
& (Join-Path $root 'build\Release\tests\h3_unit.exe') | Select-Object -Last 1
